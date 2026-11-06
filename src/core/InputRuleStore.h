#pragma once

#include "core/Models.h"

#include <QHash>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QVector>

namespace private_ime {

class InputRuleStore {
public:
    bool load(const QString& path);
    bool save() const;
    bool reload();

    const QVector<InputRule>& rules() const;
    QVector<InputRule>& rules();

    bool hasEnabledRules() const;
    bool hasShrinkRules() const;
    QStringList variantsForSegment(const QString& segment) const;
    static bool isValidRule(const InputRule& rule, QString* error = nullptr);

    const QString& path() const;
    QString lastError() const;

    static QString normalizeForm(const QString& value);

private:
    QString path_;
    mutable QString lastError_;
    QVector<InputRule> rules_;
    mutable QHash<QString, QRegularExpression> regexCache_;
};

}  // namespace private_ime
