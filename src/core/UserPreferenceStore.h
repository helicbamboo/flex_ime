#pragma once

#include "core/Models.h"

#include <QHash>
#include <QString>

namespace private_ime {

class UserPreferenceStore {
public:
    bool load(const QString& path);
    bool save() const;

    const UserCandidateStats& statsFor(const QString& text) const;
    UserCandidateStats& mutableStatsFor(const QString& text);
    void recordSelection(const QString& text, qint64 selectedAtMs);
    void recordRejection(const QString& text);

    const QHash<QString, UserCandidateStats>& allStats() const;
    const QString& path() const;
    QString lastError() const;

private:
    QString path_;
    mutable QString lastError_;
    QHash<QString, UserCandidateStats> stats_;
    UserCandidateStats emptyStats_;
};

}  // namespace private_ime

