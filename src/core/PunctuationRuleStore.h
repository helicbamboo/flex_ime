#pragma once

#include <QString>
#include <QVector>

#include <cstdint>

namespace private_ime {

struct PunctuationConversionRule {
    QString id;
    std::uint32_t virtualKey = 0;
    bool shiftDown = false;
    QString keyLabel;
    QString primaryOutput;
    QString alternateOutput;
    bool enabled = true;
};

class PunctuationRuleStore {
public:
    bool load();
    bool save() const;

    const QVector<PunctuationConversionRule>& rules() const;
    QVector<PunctuationConversionRule>& rules();

    const PunctuationConversionRule* ruleFor(std::uint32_t virtualKey,
                                             bool shiftDown) const;
    static QVector<PunctuationConversionRule> defaultRules();

    QString lastError() const;

private:
    mutable QString lastError_;
    QVector<PunctuationConversionRule> rules_ = defaultRules();
};

}  // namespace private_ime
