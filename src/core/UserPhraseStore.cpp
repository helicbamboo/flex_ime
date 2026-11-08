#include "core/UserPhraseStore.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>

#include <algorithm>

namespace private_ime {

namespace {

constexpr int kPhraseStoreVersion = 4;
constexpr int kPhraseBasePriorityMigrationVersion = 2;
constexpr int kLegacyDefaultPhraseBasePriority = 50;

QString normalizedPinyin(const QString& value) {
    QString normalized;
    normalized.reserve(value.size());
    for (const QChar character : value) {
        if (character.isLetterOrNumber()) {
            normalized.append(character.toLower());
        }
    }
    return normalized;
}

}  // namespace

bool UserPhraseStore::load(const QString& path) {
    path_ = path;
    lastError_.clear();
    phrases_.clear();
    rebuildSearchIndex();

    QFile file(path_);
    if (!file.exists()) {
        return true;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        lastError_ = QStringLiteral("无法打开用户词组库：%1").arg(file.errorString());
        rebuildSearchIndex();
        return false;
    }

    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        lastError_ = QStringLiteral("用户词组库 JSON 无效：%1")
                         .arg(parseError.errorString());
        rebuildSearchIndex();
        return false;
    }

    const auto root = document.object();
    const auto phraseArray =
        root.value(QStringLiteral("phrases")).toArray();
    const int storedVersion =
        root.value(QStringLiteral("version")).toInt(1);
    const bool migrateLegacyDefaults =
        storedVersion < kPhraseBasePriorityMigrationVersion;
    QVector<UserPhrase> loaded;
    loaded.reserve(phraseArray.size());
    QSet<QString> seenKeys;
    for (const auto& value : phraseArray) {
        if (!value.isObject()) {
            continue;
        }

        const auto object = value.toObject();
        UserPhrase phrase;
        phrase.text = object.value(QStringLiteral("text")).toString().trimmed();
        phrase.pinyin =
            object.value(QStringLiteral("pinyin")).toString().trimmed().toLower();
        int basePriority = object.value(QStringLiteral("priority"))
                               .toInt(kDefaultUserPhraseBasePriority);
        if (migrateLegacyDefaults &&
            basePriority == kLegacyDefaultPhraseBasePriority) {
            basePriority = kDefaultUserPhraseBasePriority;
        }
        phrase.basePriority = std::clamp(
            basePriority, 0, 1000);
        phrase.selectionCount =
            std::max(0, object.value(QStringLiteral("selections")).toInt());
        phrase.selectionCountOffset = std::clamp(
            object.value(QStringLiteral("selectionOffset")).toInt(),
            -kSelectionCountOffsetLimit, kSelectionCountOffsetLimit);
        phrase.lastSelectedMs = static_cast<qint64>(
            object.value(QStringLiteral("lastSelected")).toDouble());
        phrase.recentUsage =
            std::max(0.0,
                     object.value(QStringLiteral("recentUsage")).toDouble());
        phrase.recentSequence = std::max<qint64>(
            0, static_cast<qint64>(
                   object.value(QStringLiteral("recentSequence")).toDouble()));

        if (phrase.text.toUcs4().size() < 2 ||
            normalizedPinyin(phrase.pinyin).isEmpty()) {
            continue;
        }
        const auto key = phraseKey(phrase.text, phrase.pinyin);
        if (!seenKeys.contains(key)) {
            seenKeys.insert(key);
            loaded.append(phrase);
        }
    }

    file.close();
    phrases_ = std::move(loaded);
    rebuildSearchIndex();
    if (storedVersion < kPhraseStoreVersion) {
        save();
    }
    return true;
}

bool UserPhraseStore::save() const {
    if (path_.isEmpty()) {
        lastError_ = QStringLiteral("用户词组库路径为空。");
        return false;
    }

    QJsonArray phraseArray;
    for (const auto& phrase : phrases_) {
        QJsonObject object;
        object.insert(QStringLiteral("text"), phrase.text);
        object.insert(QStringLiteral("pinyin"), phrase.pinyin);
        object.insert(QStringLiteral("priority"), phrase.basePriority);
        object.insert(QStringLiteral("selections"), phrase.selectionCount);
        object.insert(QStringLiteral("selectionOffset"),
                      phrase.selectionCountOffset);
        object.insert(QStringLiteral("lastSelected"),
                      static_cast<double>(phrase.lastSelectedMs));
        object.insert(QStringLiteral("recentUsage"), phrase.recentUsage);
        object.insert(QStringLiteral("recentSequence"),
                      static_cast<double>(phrase.recentSequence));
        phraseArray.append(object);
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), kPhraseStoreVersion);
    root.insert(QStringLiteral("phrases"), phraseArray);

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

bool UserPhraseStore::reload() {
    return load(path_);
}

const QVector<UserPhrase>& UserPhraseStore::phrases() const {
    return phrases_;
}

const QVector<int>& UserPhraseStore::phraseIndicesForInitial(
    QChar initial) const {
    static const QVector<int> empty;
    const auto iterator =
        phraseIndicesByInitial_.constFind(initial.toLower());
    return iterator == phraseIndicesByInitial_.cend()
               ? empty
               : iterator.value();
}

QVector<int> UserPhraseStore::phraseIndicesForInitials(
    const QSet<QChar>& initials) const {
    QVector<int> indices;
    for (const auto initial : initials) {
        indices += phraseIndicesForInitial(initial);
    }
    std::sort(indices.begin(), indices.end());
    return indices;
}

QVector<int> UserPhraseStore::phraseIndicesWithPrefix(
    const QString& prefix, bool longerThanPrefix) const {
    QVector<int> indices;
    if (prefix.isEmpty()) {
        return indices;
    }

    const auto iterator = std::lower_bound(
        textSortedIndices_.cbegin(), textSortedIndices_.cend(), prefix,
        [this](int phraseIndex, const QString& value) {
            return phrases_.at(phraseIndex).text < value;
        });
    for (auto current = iterator; current != textSortedIndices_.cend();
         ++current) {
        const auto& phrase = phrases_.at(*current);
        if (!phrase.text.startsWith(prefix)) {
            break;
        }
        if (longerThanPrefix && phrase.text.size() <= prefix.size()) {
            continue;
        }
        indices.append(*current);
    }
    return indices;
}

const QString& UserPhraseStore::normalizedPinyinAt(int index) const {
    static const QString empty;
    if (index < 0 || index >= normalizedPinyins_.size()) {
        return empty;
    }
    return normalizedPinyins_.at(index);
}

void UserPhraseStore::recordCompletedInput(const QString& text,
                                           const QString& pinyin,
                                           qint64 completedAtMs,
                                           qint64 selectionSequence,
                                           bool countSelection) {
    const auto cleanText = text.trimmed();
    const auto cleanPinyin = pinyin.trimmed().toLower();
    if (cleanText.toUcs4().size() < 2 ||
        normalizedPinyin(cleanPinyin).isEmpty()) {
        return;
    }

    const auto key = phraseKey(cleanText, cleanPinyin);
    const auto indexIterator = phraseIndicesByKey_.constFind(key);
    if (indexIterator != phraseIndicesByKey_.cend()) {
        auto& phrase = phrases_[indexIterator.value()];
        if (countSelection) {
            ++phrase.selectionCount;
            phrase.recentUsage =
                decayedRecentUsage(
                    phrase.recentUsage, phrase.recentSequence,
                    selectionSequence) +
                1.0;
            phrase.recentSequence = selectionSequence;
        }
        phrase.lastSelectedMs = completedAtMs;
        return;
    }

    UserPhrase phrase;
    phrase.text = cleanText;
    phrase.pinyin = cleanPinyin;
    phrase.selectionCount = countSelection ? 1 : 0;
    phrase.lastSelectedMs = completedAtMs;
    if (countSelection) {
        phrase.recentUsage = 1.0;
        phrase.recentSequence = selectionSequence;
    }
    phrases_.append(phrase);
    appendToSearchIndex(phrases_.size() - 1);
}

void UserPhraseStore::recordCandidateSelection(const QString& text,
                                               const QString& pinyin,
                                               qint64 selectedAtMs,
                                               qint64 selectionSequence) {
    const auto key = phraseKey(text, pinyin);
    const auto indexIterator = phraseIndicesByKey_.constFind(key);
    if (indexIterator == phraseIndicesByKey_.cend()) {
        return;
    }
    auto& phrase = phrases_[indexIterator.value()];
    ++phrase.selectionCount;
    phrase.lastSelectedMs = selectedAtMs;
    phrase.recentUsage =
        decayedRecentUsage(
            phrase.recentUsage, phrase.recentSequence,
            selectionSequence) +
        1.0;
    phrase.recentSequence = selectionSequence;
}

bool UserPhraseStore::setSelectionCountOffset(const QString& text,
                                              const QString& pinyin,
                                              int offset) {
    const auto key = phraseKey(text, pinyin);
    const auto indexIterator = phraseIndicesByKey_.constFind(key);
    if (indexIterator == phraseIndicesByKey_.cend()) {
        return false;
    }
    phrases_[indexIterator.value()].selectionCountOffset =
        std::clamp(offset, -kSelectionCountOffsetLimit,
                   kSelectionCountOffsetLimit);
    return true;
}

bool UserPhraseStore::setBasePriority(int index, int basePriority) {
    if (index < 0 || index >= phrases_.size()) {
        return false;
    }
    phrases_[index].basePriority = std::clamp(basePriority, 0, 1000);
    return true;
}

bool UserPhraseStore::removePhrase(int index) {
    if (index < 0 || index >= phrases_.size()) {
        return false;
    }
    phrases_.removeAt(index);
    rebuildSearchIndex();
    return true;
}

const QString& UserPhraseStore::path() const {
    return path_;
}

QString UserPhraseStore::lastError() const {
    return lastError_;
}

QString UserPhraseStore::phraseKey(const QString& text, const QString& pinyin) {
    return text + QChar(0x1f) + normalizedPinyin(pinyin);
}

void UserPhraseStore::rebuildSearchIndex() {
    normalizedPinyins_.clear();
    normalizedPinyins_.reserve(phrases_.size());
    textSortedIndices_.clear();
    textSortedIndices_.reserve(phrases_.size());
    phraseIndicesByInitial_.clear();
    phraseIndicesByKey_.clear();

    for (int index = 0; index < phrases_.size(); ++index) {
        const auto& phrase = phrases_.at(index);
        const auto normalized = normalizedPinyin(phrase.pinyin);
        normalizedPinyins_.append(normalized);
        textSortedIndices_.append(index);
        phraseIndicesByKey_.insert(
            phraseKey(phrase.text, phrase.pinyin), index);
        if (!normalized.isEmpty()) {
            phraseIndicesByInitial_[normalized.front()].append(index);
        }
    }

    std::sort(
        textSortedIndices_.begin(), textSortedIndices_.end(),
        [this](int left, int right) {
            const auto comparison =
                phrases_.at(left).text.compare(phrases_.at(right).text);
            return comparison == 0 ? left < right : comparison < 0;
        });
}

void UserPhraseStore::appendToSearchIndex(int index) {
    if (index < 0 || index >= phrases_.size()) {
        return;
    }

    const auto& phrase = phrases_.at(index);
    const auto normalized = normalizedPinyin(phrase.pinyin);
    normalizedPinyins_.append(normalized);
    phraseIndicesByKey_.insert(phraseKey(phrase.text, phrase.pinyin), index);
    if (!normalized.isEmpty()) {
        phraseIndicesByInitial_[normalized.front()].append(index);
    }

    const auto insertion = std::lower_bound(
        textSortedIndices_.begin(), textSortedIndices_.end(), index,
        [this](int left, int right) {
            const auto comparison =
                phrases_.at(left).text.compare(phrases_.at(right).text);
            return comparison == 0 ? left < right : comparison < 0;
        });
    textSortedIndices_.insert(insertion, index);
}

}  // namespace private_ime
