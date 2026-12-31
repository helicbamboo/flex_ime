#include "core/CustomLanguageStore.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QUuid>

namespace private_ime {

namespace {

constexpr int kCustomLanguageStoreVersion = 1;

bool isValidSequence(const QString& sequence) {
    if (sequence.isEmpty()) {
        return false;
    }
    for (const QChar character : sequence) {
        if (character.isNull() || character.category() == QChar::Other_Control) {
            return false;
        }
    }
    return true;
}

}  // namespace

bool CustomLanguageStore::load(const QString& path) {
    path_ = path;
    lastError_.clear();
    groups_.clear();

    QFile file(path_);
    if (!file.exists()) {
        return true;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        lastError_ =
            QStringLiteral("无法打开自定义语言组：%1").arg(file.errorString());
        return false;
    }

    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        lastError_ = QStringLiteral("自定义语言组 JSON 无效：%1")
                         .arg(parseError.errorString());
        return false;
    }

    QSet<QString> seenIds;
    const auto groupArray =
        document.object().value(QStringLiteral("groups")).toArray();
    for (const auto& groupValue : groupArray) {
        if (!groupValue.isObject()) {
            continue;
        }

        const auto groupObject = groupValue.toObject();
        CustomLanguageGroup group;
        group.id = groupObject.value(QStringLiteral("id")).toString().trimmed();
        group.name =
            groupObject.value(QStringLiteral("name")).toString().trimmed();
        group.includeInCycle =
            groupObject.value(QStringLiteral("includeInCycle")).toBool(true);
        if (group.name.isEmpty()) {
            continue;
        }
        if (group.id.isEmpty() || seenIds.contains(group.id)) {
            group.id = createGroupId();
        }
        seenIds.insert(group.id);

        const auto ruleArray =
            groupObject.value(QStringLiteral("rules")).toArray();
        for (const auto& ruleValue : ruleArray) {
            if (!ruleValue.isObject()) {
                continue;
            }
            const auto ruleObject = ruleValue.toObject();
            CustomLanguageRule rule;
            rule.sequence =
                ruleObject.value(QStringLiteral("sequence")).toString();
            rule.output =
                ruleObject.value(QStringLiteral("output")).toString();
            rule.enabled =
                ruleObject.value(QStringLiteral("enabled")).toBool(true);
            if (isValidRule(rule)) {
                group.rules.append(rule);
            }
        }
        groups_.append(group);
    }

    return true;
}

bool CustomLanguageStore::save() const {
    if (path_.isEmpty()) {
        lastError_ = QStringLiteral("自定义语言组路径为空。");
        return false;
    }

    QJsonArray groupArray;
    for (const auto& group : groups_) {
        QJsonArray ruleArray;
        for (const auto& rule : group.rules) {
            if (!isValidRule(rule)) {
                continue;
            }
            QJsonObject ruleObject;
            ruleObject.insert(QStringLiteral("sequence"), rule.sequence);
            ruleObject.insert(QStringLiteral("output"), rule.output);
            ruleObject.insert(QStringLiteral("enabled"), rule.enabled);
            ruleArray.append(ruleObject);
        }

        QJsonObject groupObject;
        groupObject.insert(QStringLiteral("id"), group.id);
        groupObject.insert(QStringLiteral("name"), group.name);
        groupObject.insert(QStringLiteral("includeInCycle"),
                           group.includeInCycle);
        groupObject.insert(QStringLiteral("rules"), ruleArray);
        groupArray.append(groupObject);
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), kCustomLanguageStoreVersion);
    root.insert(QStringLiteral("groups"), groupArray);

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

bool CustomLanguageStore::reload() {
    return load(path_);
}

const QVector<CustomLanguageGroup>& CustomLanguageStore::groups() const {
    return groups_;
}

QVector<CustomLanguageGroup>& CustomLanguageStore::groups() {
    return groups_;
}

const CustomLanguageGroup* CustomLanguageStore::groupById(
    const QString& id) const {
    const int index = indexOfGroup(id);
    return index >= 0 ? &groups_.at(index) : nullptr;
}

int CustomLanguageStore::indexOfGroup(const QString& id) const {
    for (int index = 0; index < groups_.size(); ++index) {
        if (groups_.at(index).id == id) {
            return index;
        }
    }
    return -1;
}

QString CustomLanguageStore::createGroupId() {
    return QStringLiteral("group-") +
           QUuid::createUuid().toString(QUuid::WithoutBraces);
}

bool CustomLanguageStore::isValidGroupName(const QString& name,
                                           QString* error) {
    if (name.trimmed().isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("语言组名称不能为空。");
        }
        return false;
    }
    return true;
}

bool CustomLanguageStore::isValidRule(const CustomLanguageRule& rule,
                                      QString* error) {
    if (!isValidSequence(rule.sequence)) {
        if (error != nullptr) {
            *error = QStringLiteral("触发字符不能为空，也不能包含换行或控制字符。");
        }
        return false;
    }
    if (rule.output.isEmpty()) {
        if (error != nullptr) {
            *error = QStringLiteral("替换结果不能为空。");
        }
        return false;
    }
    return true;
}

const QString& CustomLanguageStore::path() const {
    return path_;
}

QString CustomLanguageStore::lastError() const {
    return lastError_;
}

}  // namespace private_ime
