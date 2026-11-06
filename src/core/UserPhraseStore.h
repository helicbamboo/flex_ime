#pragma once

#include "core/Models.h"

#include <QString>
#include <QVector>

namespace private_ime {

class UserPhraseStore {
public:
    bool load(const QString& path);
    bool save() const;
    bool reload();

    const QVector<UserPhrase>& phrases() const;
    QVector<UserPhrase>& phrases();

    void recordCompletedInput(const QString& text,
                              const QString& pinyin,
                              qint64 completedAtMs,
                              bool countSelection = true);
    void recordCandidateSelection(const QString& text,
                                  const QString& pinyin,
                                  qint64 selectedAtMs);
    bool removePhrase(int index);

    const QString& path() const;
    QString lastError() const;

private:
    static QString phraseKey(const QString& text, const QString& pinyin);

    QString path_;
    mutable QString lastError_;
    QVector<UserPhrase> phrases_;
};

}  // namespace private_ime
