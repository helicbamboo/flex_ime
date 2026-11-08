#include "core/ContinuationStore.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>

#include <algorithm>

namespace private_ime {

namespace {

constexpr int kContinuationStoreVersion = 1;

QString pairKey(const QString& fromText, const QString& toText) {
    return fromText + QChar(0x1f) + toText;
}

}  // namespace

bool ContinuationStore::load(const QString& path) {
    path_ = path;
    lastError_.clear();
    pairsByFrom_.clear();

    QFile file(path_);
    if (!file.exists()) {
        return true;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        lastError_ =
            QStringLiteral("无法打开连续词记录：%1").arg(file.errorString());
        return false;
    }

    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        lastError_ = QStringLiteral("连续词记录 JSON 无效：%1")
                         .arg(parseError.errorString());
        return false;
    }

    const auto root = document.object();
    const auto pairArray = root.value(QStringLiteral("pairs")).toArray();
    QSet<QString> seenKeys;
    for (const auto& value : pairArray) {
        if (!value.isObject()) {
            continue;
        }

        const auto object = value.toObject();
        ContinuationPair pair;
        pair.fromText = cleanText(
            object.value(QStringLiteral("fromText")).toString());
        pair.toText = cleanText(
            object.value(QStringLiteral("toText")).toString());
        if (!isValidText(pair.fromText) || !isValidText(pair.toText)) {
            continue;
        }

        const auto key = pairKey(pair.fromText, pair.toText);
        if (seenKeys.contains(key)) {
            continue;
        }
        seenKeys.insert(key);

        pair.selectionCount =
            std::max(0, object.value(QStringLiteral("selections")).toInt());
        pair.lastSelectedMs = static_cast<qint64>(
            object.value(QStringLiteral("lastSelected")).toDouble());
        pair.recentUsage =
            std::max(0.0,
                     object.value(QStringLiteral("recentUsage")).toDouble());
        pair.recentSequence = std::max<qint64>(
            0, static_cast<qint64>(
                   object.value(QStringLiteral("recentSequence")).toDouble()));
        pairsByFrom_[pair.fromText].append(pair);
    }

    file.close();
    return true;
}

bool ContinuationStore::save() const {
    if (path_.isEmpty()) {
        lastError_ = QStringLiteral("连续词记录路径为空。");
        return false;
    }

    QStringList fromTexts = pairsByFrom_.keys();
    std::sort(fromTexts.begin(), fromTexts.end());

    QJsonArray pairArray;
    for (const auto& fromText : fromTexts) {
        auto pairs = pairsByFrom_.value(fromText);
        std::sort(pairs.begin(), pairs.end(),
                  [](const auto& left, const auto& right) {
                      if (left.selectionCount != right.selectionCount) {
                          return left.selectionCount > right.selectionCount;
                      }
                      return left.toText < right.toText;
                  });
        for (const auto& pair : pairs) {
            QJsonObject object;
            object.insert(QStringLiteral("fromText"), pair.fromText);
            object.insert(QStringLiteral("toText"), pair.toText);
            object.insert(QStringLiteral("selections"),
                          pair.selectionCount);
            object.insert(QStringLiteral("lastSelected"),
                          static_cast<double>(pair.lastSelectedMs));
            object.insert(QStringLiteral("recentUsage"),
                          pair.recentUsage);
            object.insert(QStringLiteral("recentSequence"),
                          static_cast<double>(pair.recentSequence));
            pairArray.append(object);
        }
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), kContinuationStoreVersion);
    root.insert(QStringLiteral("pairs"), pairArray);

    QSaveFile file(path_);
    if (!file.open(QIODevice::WriteOnly)) {
        lastError_ = file.errorString();
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        lastError_ = file.errorString();
        return false;
    }
    return true;
}

bool ContinuationStore::reload() {
    return load(path_);
}

QVector<ContinuationPair> ContinuationStore::pairsFor(
    const QString& fromText) const {
    return pairsByFrom_.value(cleanText(fromText));
}

QVector<ContinuationPair> ContinuationStore::allPairs() const {
    QVector<ContinuationPair> result;
    result.reserve(pairCount());
    for (auto iterator = pairsByFrom_.cbegin();
         iterator != pairsByFrom_.cend(); ++iterator) {
        result.append(iterator.value());
    }
    std::sort(result.begin(), result.end(),
              [](const auto& left, const auto& right) {
                  if (left.selectionCount != right.selectionCount) {
                      return left.selectionCount > right.selectionCount;
                  }
                  if (left.recentUsage != right.recentUsage) {
                      return left.recentUsage > right.recentUsage;
                  }
                  if (left.lastSelectedMs != right.lastSelectedMs) {
                      return left.lastSelectedMs > right.lastSelectedMs;
                  }
                  if (left.fromText != right.fromText) {
                      return left.fromText < right.fromText;
                  }
                  return left.toText < right.toText;
              });
    return result;
}

int ContinuationStore::pairCount() const {
    int count = 0;
    for (auto iterator = pairsByFrom_.cbegin();
         iterator != pairsByFrom_.cend(); ++iterator) {
        count += iterator.value().size();
    }
    return count;
}

bool ContinuationStore::removePair(const QString& fromText,
                                   const QString& toText) {
    const auto cleanFrom = cleanText(fromText);
    const auto cleanTo = cleanText(toText);
    auto iterator = pairsByFrom_.find(cleanFrom);
    if (iterator == pairsByFrom_.end()) {
        return false;
    }

    auto& pairs = iterator.value();
    const auto pairIterator = std::find_if(
        pairs.begin(), pairs.end(),
        [&cleanTo](const auto& pair) { return pair.toText == cleanTo; });
    if (pairIterator == pairs.end()) {
        return false;
    }

    pairs.erase(pairIterator);
    if (pairs.isEmpty()) {
        pairsByFrom_.erase(iterator);
    }
    return true;
}

int ContinuationStore::clearPairs() {
    const int count = pairCount();
    pairsByFrom_.clear();
    return count;
}

void ContinuationStore::recordCooccurrence(const QString& fromText,
                                           const QString& toText,
                                           qint64 observedAtMs) {
    const auto cleanFrom = cleanText(fromText);
    const auto cleanTo = cleanText(toText);
    if (!isValidText(cleanFrom) || !isValidText(cleanTo)) {
        return;
    }

    auto& pairs = pairsByFrom_[cleanFrom];
    auto iterator = std::find_if(
        pairs.begin(), pairs.end(),
        [&cleanTo](const auto& pair) { return pair.toText == cleanTo; });
    if (iterator == pairs.end()) {
        ContinuationPair pair;
        pair.fromText = cleanFrom;
        pair.toText = cleanTo;
        pair.lastSelectedMs = observedAtMs;
        pairs.append(pair);
        return;
    }

    iterator->lastSelectedMs = observedAtMs;
}

void ContinuationStore::recordSelection(const QString& fromText,
                                        const QString& toText,
                                        qint64 selectedAtMs,
                                        qint64 selectionSequence) {
    const auto cleanFrom = cleanText(fromText);
    const auto cleanTo = cleanText(toText);
    if (!isValidText(cleanFrom) || !isValidText(cleanTo)) {
        return;
    }

    auto& pairs = pairsByFrom_[cleanFrom];
    auto iterator = std::find_if(
        pairs.begin(), pairs.end(),
        [&cleanTo](const auto& pair) { return pair.toText == cleanTo; });
    if (iterator == pairs.end()) {
        ContinuationPair pair;
        pair.fromText = cleanFrom;
        pair.toText = cleanTo;
        pair.selectionCount = 1;
        pair.lastSelectedMs = selectedAtMs;
        pair.recentUsage = 1.0;
        pair.recentSequence = selectionSequence;
        pairs.append(pair);
        return;
    }

    ++iterator->selectionCount;
    iterator->lastSelectedMs = selectedAtMs;
    iterator->recentUsage =
        decayedRecentUsage(
            iterator->recentUsage, iterator->recentSequence,
            selectionSequence) +
        1.0;
    iterator->recentSequence = selectionSequence;
}

const QString& ContinuationStore::path() const {
    return path_;
}

QString ContinuationStore::lastError() const {
    return lastError_;
}

QString ContinuationStore::cleanText(const QString& text) {
    return text.trimmed();
}

bool ContinuationStore::isValidText(const QString& text) {
    return !cleanText(text).isEmpty() && text.size() <= 64;
}

}  // namespace private_ime
