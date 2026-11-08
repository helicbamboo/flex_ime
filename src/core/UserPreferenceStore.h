#pragma once

#include "core/Models.h"

#include <QHash>
#include <QString>

namespace private_ime {

class CandidateRepository;
class InputRouteStore;

class UserPreferenceStore {
public:
    bool load(const QString& path);
    bool save() const;

    const UserCandidateStats& statsFor(const QString& text) const;
    const UserCandidateStats& statsFor(const QString& text,
                                       const QString& pinyin) const;
    UserCandidateStats& mutableStatsFor(const QString& text);
    void recordSelection(const QString& text, qint64 selectedAtMs,
                         qint64 selectionSequence = 0);
    void recordSelection(const QString& text, const QString& pinyin,
                         qint64 selectedAtMs,
                         qint64 selectionSequence = 0);
    void recordRejection(const QString& text);
    void recordRejection(const QString& text, const QString& pinyin);
    bool setSelectionCountOffset(const QString& text, const QString& pinyin,
                                 int offset);

    bool migrateLegacyStats(const InputRouteStore& routes,
                            const CandidateRepository& repository);

    const QHash<QString, UserCandidateStats>& allStats() const;
    const QString& path() const;
    QString lastError() const;

private:
    static QString canonicalPinyin(const QString& value);
    static QString statsKey(const QString& text, const QString& pinyin);

    QString path_;
    mutable QString lastError_;
    QHash<QString, UserCandidateStats> stats_;
    QHash<QString, UserCandidateStats> legacyStats_;
    bool legacyFileLoaded_ = false;
    UserCandidateStats emptyStats_;
};

}  // namespace private_ime

