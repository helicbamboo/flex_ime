#pragma once

#include "core/Models.h"

#include <QHash>
#include <QSet>
#include <QString>
#include <QVector>

namespace private_ime {

class CandidateRepository {
public:
    bool load(const QString& path);
    bool save(const QString& path) const;
    bool reload();

    const QVector<CandidateDefinition>& candidates() const;

    const QString& path() const;
    QString lastError() const;

    void addCandidate(const CandidateDefinition& candidate);
    bool updateCandidate(int index,
                         const CandidateDefinition& candidate);
    bool removeCandidate(int index);
    int nextSortOrder() const;
    const QVector<int>& candidateIndicesForInitial(QChar initial) const;
    QVector<int> candidateIndicesForInitials(
        const QSet<QChar>& initials) const;
    const QString& normalizedPinyinAt(int index) const;

private:
    void rebuildSearchIndex();

    QString path_;
    QString lastError_;
    QVector<CandidateDefinition> candidates_;
    QVector<QString> normalizedPinyins_;
    QHash<QChar, QVector<int>> candidateIndicesByInitial_;
};

}  // namespace private_ime

