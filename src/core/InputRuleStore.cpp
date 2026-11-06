#include "core/InputRuleStore.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>

namespace private_ime {

namespace {

QString qtRegularExpressionReplacement(const QString& replacement) {
    QString converted;
    converted.reserve(replacement.size());
    for (int index = 0; index < replacement.size(); ++index) {
        const auto character = replacement.at(index);
        if (character == QLatin1Char('$') &&
            index + 1 < replacement.size()) {
            const auto next = replacement.at(index + 1);
            if (next == QLatin1Char('$')) {
                converted.append(QLatin1Char('$'));
                ++index;
                continue;
            }
            if (next >= QLatin1Char('1') && next <= QLatin1Char('9')) {
                converted.append(QLatin1Char('\\'));
                converted.append(next);
                ++index;
                continue;
            }
        }
        converted.append(character);
    }
    return converted;
}

}  // namespace

bool InputRuleStore::load(const QString& path) {
    path_ = path;
    lastError_.clear();
    rules_.clear();

    QFile file(path_);
    if (!file.exists()) {
        return true;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        lastError_ = QStringLiteral("无法打开输入规则：%1").arg(file.errorString());
        return false;
    }

    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        lastError_ = QStringLiteral("输入规则 JSON 无效：%1")
                         .arg(parseError.errorString());
        return false;
    }

    const auto ruleArray =
        document.object().value(QStringLiteral("rules")).toArray();
    QVector<InputRule> loaded;
    loaded.reserve(ruleArray.size());
    for (const auto& value : ruleArray) {
        if (!value.isObject()) {
            continue;
        }

        const auto object = value.toObject();
        InputRule rule;
        rule.enabled =
            object.value(QStringLiteral("enabled")).toBool(true);
        rule.useRegex =
            object.value(QStringLiteral("regex")).toBool(true);
        const auto from = object.value(QStringLiteral("from")).toString();
        const auto to = object.value(QStringLiteral("to")).toString();
        rule.from = rule.useRegex ? from.trimmed() : normalizeForm(from);
        rule.to = rule.useRegex ? to.trimmed() : normalizeForm(to);
        if (rule.from.isEmpty() || rule.to.isEmpty()) {
            continue;
        }
        loaded.append(rule);
    }

    rules_ = std::move(loaded);
    return true;
}

bool InputRuleStore::save() const {
    if (path_.isEmpty()) {
        lastError_ = QStringLiteral("输入规则路径为空。");
        return false;
    }

    QJsonArray ruleArray;
    for (const auto& rule : rules_) {
        QJsonObject object;
        object.insert(QStringLiteral("from"), rule.from);
        object.insert(QStringLiteral("to"), rule.to);
        object.insert(QStringLiteral("enabled"), rule.enabled);
        object.insert(QStringLiteral("regex"), rule.useRegex);
        ruleArray.append(object);
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), 2);
    root.insert(QStringLiteral("rules"), ruleArray);

    QSaveFile file(path_);
    if (!file.open(QIODevice::WriteOnly)) {
        lastError_ = file.errorString();
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        lastError_ = file.errorString();
        return false;
    }
    return true;
}

bool InputRuleStore::reload() {
    return load(path_);
}

const QVector<InputRule>& InputRuleStore::rules() const {
    return rules_;
}

QVector<InputRule>& InputRuleStore::rules() {
    return rules_;
}

bool InputRuleStore::hasEnabledRules() const {
    return std::any_of(rules_.cbegin(), rules_.cend(),
                       [](const auto& rule) {
                           return rule.enabled && isValidRule(rule);
                       });
}

bool InputRuleStore::hasShrinkRules() const {
    return std::any_of(
        rules_.cbegin(), rules_.cend(), [](const auto& rule) {
            return rule.enabled && isValidRule(rule) &&
                   (rule.useRegex ||
                    rule.from.size() > rule.to.size());
        });
}

QStringList InputRuleStore::variantsForSegment(
    const QString& segment) const {
    QStringList variants{segment};
    for (const auto& rule : rules_) {
        if (!rule.enabled ||
            (!rule.useRegex && rule.from == rule.to) ||
            !isValidRule(rule)) {
            continue;
        }

        QStringList additions;
        const auto replacement =
            rule.useRegex ? qtRegularExpressionReplacement(rule.to)
                          : rule.to;
        for (const auto& variant : variants) {
            QString transformed = variant;
            if (rule.useRegex) {
                auto iterator = regexCache_.find(rule.from);
                if (iterator == regexCache_.end()) {
                    iterator = regexCache_.insert(
                        rule.from, QRegularExpression(rule.from));
                }
                const auto& expression = iterator.value();
                bool hasZeroWidthMatch = false;
                auto matches = expression.globalMatch(transformed);
                while (matches.hasNext()) {
                    if (matches.next().capturedLength() == 0) {
                        hasZeroWidthMatch = true;
                        break;
                    }
                }
                if (hasZeroWidthMatch) {
                    continue;
                }
                transformed.replace(expression, replacement);
            } else {
                transformed.replace(rule.from, replacement);
            }

            if (transformed != variant &&
                !variants.contains(transformed) &&
                !additions.contains(transformed)) {
                additions.append(transformed);
            }
        }
        variants.append(additions);
    }
    return variants;
}

bool InputRuleStore::isValidRule(const InputRule& rule, QString* error) {
    if (rule.from.isEmpty() || rule.to.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("两侧都不能为空。");
        }
        return false;
    }
    if (!rule.useRegex) {
        return true;
    }

    const QRegularExpression expression(rule.from);
    if (!expression.isValid()) {
        if (error != nullptr) {
            *error = expression.errorString();
        }
        return false;
    }
    const auto emptyMatch = expression.match(QString());
    if (emptyMatch.hasMatch() && emptyMatch.capturedLength() == 0) {
        if (error != nullptr) {
            *error = QStringLiteral("正则表达式不能匹配空字符串。");
        }
        return false;
    }
    return true;
}

const QString& InputRuleStore::path() const {
    return path_;
}

QString InputRuleStore::lastError() const {
    return lastError_;
}

QString InputRuleStore::normalizeForm(const QString& value) {
    QString normalized;
    normalized.reserve(value.size());
    for (const QChar character : value) {
        if (character.isLetterOrNumber()) {
            normalized.append(character.toLower());
        }
    }
    return normalized;
}

}  // namespace private_ime
