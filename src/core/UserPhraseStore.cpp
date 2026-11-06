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

    QFile file(path_);
    if (!file.exists()) {
        return true;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        lastError_ = QStringLiteral("无法打开用户词组库：%1").arg(file.errorString());
        return false;
    }

    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        lastError_ = QStringLiteral("用户词组库 JSON 无效：%1")
                         .arg(parseError.errorString());
        return false;
    }

    const auto phraseArray =
        document.object().value(QStringLiteral("phrases")).toArray();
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
        phrase.basePriority = std::clamp(
            object.value(QStringLiteral("priority")).toInt(50), 0, 1000);
        phrase.selectionCount =
            std::max(0, object.value(QStringLiteral("selections")).toInt());
        phrase.lastSelectedMs = static_cast<qint64>(
            object.value(QStringLiteral("lastSelected")).toDouble());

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

    phrases_ = std::move(loaded);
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
        object.insert(QStringLiteral("lastSelected"),
                      static_cast<double>(phrase.lastSelectedMs));
        phraseArray.append(object);
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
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

QVector<UserPhrase>& UserPhraseStore::phrases() {
    return phrases_;
}

void UserPhraseStore::recordCompletedInput(const QString& text,
                                           const QString& pinyin,
                                           qint64 completedAtMs,
                                           bool countSelection) {
    const auto cleanText = text.trimmed();
    const auto cleanPinyin = pinyin.trimmed().toLower();
    if (cleanText.toUcs4().size() < 2 ||
        normalizedPinyin(cleanPinyin).isEmpty()) {
        return;
    }

    const auto key = phraseKey(cleanText, cleanPinyin);
    const auto iterator = std::find_if(
        phrases_.begin(), phrases_.end(), [&key](const auto& phrase) {
            return phraseKey(phrase.text, phrase.pinyin) == key;
        });
    if (iterator != phrases_.end()) {
        if (countSelection) {
            ++iterator->selectionCount;
        }
        iterator->lastSelectedMs = completedAtMs;
        return;
    }

    UserPhrase phrase;
    phrase.text = cleanText;
    phrase.pinyin = cleanPinyin;
    phrase.selectionCount = countSelection ? 1 : 0;
    phrase.lastSelectedMs = completedAtMs;
    phrases_.append(phrase);
}

void UserPhraseStore::recordCandidateSelection(const QString& text,
                                               const QString& pinyin,
                                               qint64 selectedAtMs) {
    const auto key = phraseKey(text, pinyin);
    const auto iterator = std::find_if(
        phrases_.begin(), phrases_.end(), [&key](const auto& phrase) {
            return phraseKey(phrase.text, phrase.pinyin) == key;
        });
    if (iterator == phrases_.end()) {
        return;
    }
    ++iterator->selectionCount;
    iterator->lastSelectedMs = selectedAtMs;
}

bool UserPhraseStore::removePhrase(int index) {
    if (index < 0 || index >= phrases_.size()) {
        return false;
    }
    phrases_.removeAt(index);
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

}  // namespace private_ime
