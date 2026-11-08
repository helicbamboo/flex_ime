#pragma once

#include "core/Models.h"

#include <QHash>
#include <QString>
#include <QVector>

namespace private_ime {

class ContinuationStore {
public:
    bool load(const QString& path);
    bool save() const;
    bool reload();

    QVector<ContinuationPair> pairsFor(const QString& fromText) const;
    QVector<ContinuationPair> allPairs() const;
    int pairCount() const;
    bool removePair(const QString& fromText, const QString& toText);
    int clearPairs();
    void recordCooccurrence(const QString& fromText, const QString& toText,
                            qint64 observedAtMs);
    void recordSelection(const QString& fromText, const QString& toText,
                         qint64 selectedAtMs, qint64 selectionSequence);

    const QString& path() const;
    QString lastError() const;

private:
    static QString cleanText(const QString& text);
    static bool isValidText(const QString& text);

    QString path_;
    mutable QString lastError_;
    QHash<QString, QVector<ContinuationPair>> pairsByFrom_;
};

}  // namespace private_ime
