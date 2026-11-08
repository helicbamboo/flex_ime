#pragma once

#include "core/Models.h"

#include <QHash>
#include <QSet>
#include <QString>
#include <QVector>

namespace private_ime {

class UserPhraseStore {
public:
    bool load(const QString& path);
    bool save() const;
    bool reload();

    const QVector<UserPhrase>& phrases() const;
    const QVector<int>& phraseIndicesForInitial(QChar initial) const;
    QVector<int> phraseIndicesForInitials(const QSet<QChar>& initials) const;
    QVector<int> phraseIndicesWithPrefix(
        const QString& prefix, bool longerThanPrefix = false) const;
    const QString& normalizedPinyinAt(int index) const;

    void recordCompletedInput(const QString& text,
                              const QString& pinyin,
                              qint64 completedAtMs,
                              qint64 selectionSequence,
                              bool countSelection = true);
    void recordCandidateSelection(const QString& text,
                                  const QString& pinyin,
                                  qint64 selectedAtMs,
                                  qint64 selectionSequence);
    bool setSelectionCountOffset(const QString& text, const QString& pinyin,
                                 int offset);
    bool setBasePriority(int index, int basePriority);
    bool removePhrase(int index);

    const QString& path() const;
    QString lastError() const;

private:
    static QString phraseKey(const QString& text, const QString& pinyin);
    void rebuildSearchIndex();
    void appendToSearchIndex(int index);

    QString path_;
    mutable QString lastError_;
    QVector<UserPhrase> phrases_;
    QVector<QString> normalizedPinyins_;
    QVector<int> textSortedIndices_;
    QHash<QChar, QVector<int>> phraseIndicesByInitial_;
    QHash<QString, int> phraseIndicesByKey_;
};

}  // namespace private_ime
