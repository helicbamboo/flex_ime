#pragma once

#include <QString>
#include <QVector>

namespace private_ime {

struct CustomLanguageRule {
    QString sequence;
    QString output;
    bool enabled = true;
};

struct CustomLanguageGroup {
    QString id;
    QString name;
    bool includeInCycle = true;
    QVector<CustomLanguageRule> rules;
};

class CustomLanguageStore {
public:
    bool load(const QString& path);
    bool save() const;
    bool reload();

    const QVector<CustomLanguageGroup>& groups() const;
    QVector<CustomLanguageGroup>& groups();
    const CustomLanguageGroup* groupById(const QString& id) const;
    int indexOfGroup(const QString& id) const;

    static QString createGroupId();
    static bool isValidGroupName(const QString& name, QString* error = nullptr);
    static bool isValidRule(const CustomLanguageRule& rule,
                            QString* error = nullptr);

    const QString& path() const;
    QString lastError() const;

private:
    QString path_;
    mutable QString lastError_;
    QVector<CustomLanguageGroup> groups_;
};

}  // namespace private_ime
