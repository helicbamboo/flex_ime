#include "core/PunctuationRuleStore.h"

#include <QSettings>

#include <windows.h>

#include <algorithm>

namespace private_ime {

namespace {

constexpr char kRulesArrayKey[] = "punctuation/conversionRules";

PunctuationConversionRule makeRule(
    const char* id, std::uint32_t virtualKey, bool shiftDown,
    const QString& keyLabel, const QString& primaryOutput,
    const QString& alternateOutput = {}) {
    PunctuationConversionRule rule;
    rule.id = QString::fromLatin1(id);
    rule.virtualKey = virtualKey;
    rule.shiftDown = shiftDown;
    rule.keyLabel = keyLabel;
    rule.primaryOutput = primaryOutput;
    rule.alternateOutput = alternateOutput;
    return rule;
}

}  // namespace

bool PunctuationRuleStore::load() {
    lastError_.clear();
    rules_ = defaultRules();

    QSettings settings;
    const int ruleCount = settings.beginReadArray(
        QString::fromLatin1(kRulesArrayKey));
    for (int index = 0; index < ruleCount; ++index) {
        settings.setArrayIndex(index);
        const auto id = settings.value(QStringLiteral("id")).toString();
        if (id.isEmpty()) {
            continue;
        }

        const auto iterator = std::find_if(
            rules_.begin(), rules_.end(),
            [&id](const PunctuationConversionRule& rule) {
                return rule.id == id;
            });
        if (iterator == rules_.end()) {
            continue;
        }

        iterator->enabled =
            settings.value(QStringLiteral("enabled"),
                           iterator->enabled).toBool();
        iterator->primaryOutput =
            settings.value(QStringLiteral("primaryOutput"),
                           iterator->primaryOutput).toString();
        iterator->alternateOutput =
            settings.value(QStringLiteral("alternateOutput"),
                           iterator->alternateOutput).toString();
    }
    settings.endArray();
    if (settings.status() != QSettings::NoError) {
        lastError_ = QStringLiteral("无法读取标点转换设置。");
        return false;
    }

    return true;
}

bool PunctuationRuleStore::save() const {
    lastError_.clear();
    QSettings settings;
    settings.remove(QString::fromLatin1(kRulesArrayKey));
    settings.beginWriteArray(QString::fromLatin1(kRulesArrayKey),
                             rules_.size());
    for (int index = 0; index < rules_.size(); ++index) {
        const auto& rule = rules_.at(index);
        settings.setArrayIndex(index);
        settings.setValue(QStringLiteral("id"), rule.id);
        settings.setValue(QStringLiteral("enabled"), rule.enabled);
        settings.setValue(QStringLiteral("primaryOutput"),
                          rule.primaryOutput);
        settings.setValue(QStringLiteral("alternateOutput"),
                          rule.alternateOutput);
    }
    settings.endArray();
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        lastError_ = QStringLiteral("无法写入标点转换设置。");
        return false;
    }
    return true;
}

const QVector<PunctuationConversionRule>&
PunctuationRuleStore::rules() const {
    return rules_;
}

QVector<PunctuationConversionRule>& PunctuationRuleStore::rules() {
    return rules_;
}

const PunctuationConversionRule* PunctuationRuleStore::ruleFor(
    std::uint32_t virtualKey, bool shiftDown) const {
    const auto iterator = std::find_if(
        rules_.cbegin(), rules_.cend(),
        [virtualKey, shiftDown](const PunctuationConversionRule& rule) {
            return rule.virtualKey == virtualKey &&
                   rule.shiftDown == shiftDown;
        });
    return iterator == rules_.cend() ? nullptr : &*iterator;
}

QVector<PunctuationConversionRule>
PunctuationRuleStore::defaultRules() {
    QVector<PunctuationConversionRule> rules;
    rules.reserve(32);

    rules.append(makeRule("shift-digit-1", '1', true,
                          QStringLiteral("Shift+1  !"),
                          QStringLiteral("！")));
    rules.append(makeRule("shift-digit-2", '2', true,
                          QStringLiteral("Shift+2  @"),
                          QStringLiteral("＠")));
    rules.append(makeRule("shift-digit-3", '3', true,
                          QStringLiteral("Shift+3  #"),
                          QStringLiteral("＃")));
    rules.append(makeRule("shift-digit-4", '4', true,
                          QStringLiteral("Shift+4  $"),
                          QStringLiteral("￥")));
    rules.append(makeRule("shift-digit-5", '5', true,
                          QStringLiteral("Shift+5  %"),
                          QStringLiteral("％")));
    rules.append(makeRule("shift-digit-6", '6', true,
                          QStringLiteral("Shift+6  ^"),
                          QStringLiteral("……")));
    rules.append(makeRule("shift-digit-7", '7', true,
                          QStringLiteral("Shift+7  &"),
                          QStringLiteral("＆")));
    rules.append(makeRule("shift-digit-8", '8', true,
                          QStringLiteral("Shift+8  *"),
                          QStringLiteral("＊")));
    rules.append(makeRule("shift-digit-9", '9', true,
                          QStringLiteral("Shift+9  ("),
                          QStringLiteral("（")));
    rules.append(makeRule("shift-digit-0", '0', true,
                          QStringLiteral("Shift+0  )"),
                          QStringLiteral("）")));

    rules.append(makeRule("comma", VK_OEM_COMMA, false,
                          QStringLiteral(","),
                          QStringLiteral("，")));
    rules.append(makeRule("comma-shift", VK_OEM_COMMA, true,
                          QStringLiteral("<"),
                          QStringLiteral("《")));
    rules.append(makeRule("period", VK_OEM_PERIOD, false,
                          QStringLiteral("."),
                          QStringLiteral("。")));
    rules.append(makeRule("period-shift", VK_OEM_PERIOD, true,
                          QStringLiteral(">"),
                          QStringLiteral("》")));
    rules.append(makeRule("semicolon", VK_OEM_1, false,
                          QStringLiteral(";"),
                          QStringLiteral("；")));
    rules.append(makeRule("semicolon-shift", VK_OEM_1, true,
                          QStringLiteral(":"),
                          QStringLiteral("：")));
    rules.append(makeRule("slash", VK_OEM_2, false,
                          QStringLiteral("/"),
                          QStringLiteral("、")));
    rules.append(makeRule("slash-shift", VK_OEM_2, true,
                          QStringLiteral("?"),
                          QStringLiteral("？")));
    rules.append(makeRule("backtick", VK_OEM_3, false,
                          QStringLiteral("`"),
                          QStringLiteral("·")));
    rules.append(makeRule("backtick-shift", VK_OEM_3, true,
                          QStringLiteral("~"),
                          QStringLiteral("～")));
    rules.append(makeRule("left-bracket", VK_OEM_4, false,
                          QStringLiteral("["),
                          QStringLiteral("【")));
    rules.append(makeRule("left-bracket-shift", VK_OEM_4, true,
                          QStringLiteral("{"),
                          QStringLiteral("「")));
    rules.append(makeRule("backslash", VK_OEM_5, false,
                          QStringLiteral("\\"),
                          QStringLiteral("、")));
    rules.append(makeRule("backslash-shift", VK_OEM_5, true,
                          QStringLiteral("|"),
                          QStringLiteral("｜")));
    rules.append(makeRule("right-bracket", VK_OEM_6, false,
                          QStringLiteral("]"),
                          QStringLiteral("】")));
    rules.append(makeRule("right-bracket-shift", VK_OEM_6, true,
                          QStringLiteral("}"),
                          QStringLiteral("」")));
    rules.append(makeRule("equals", VK_OEM_PLUS, false,
                          QStringLiteral("="),
                          QStringLiteral("＝")));
    rules.append(makeRule("equals-shift", VK_OEM_PLUS, true,
                          QStringLiteral("+"),
                          QStringLiteral("＋")));
    rules.append(makeRule("minus", VK_OEM_MINUS, false,
                          QStringLiteral("-"),
                          QStringLiteral("－")));
    rules.append(makeRule("minus-shift", VK_OEM_MINUS, true,
                          QStringLiteral("_"),
                          QStringLiteral("—")));
    rules.append(makeRule("apostrophe", VK_OEM_7, false,
                          QStringLiteral("'"),
                          QStringLiteral("‘"),
                          QStringLiteral("’")));
    rules.append(makeRule("apostrophe-shift", VK_OEM_7, true,
                          QStringLiteral("\""),
                          QStringLiteral("“"),
                          QStringLiteral("”")));
    return rules;
}

QString PunctuationRuleStore::lastError() const {
    return lastError_;
}

}  // namespace private_ime
