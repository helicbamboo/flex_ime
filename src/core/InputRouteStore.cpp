#include "core/InputRouteStore.h"

#include "core/Models.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QStringList>

#include <algorithm>

namespace private_ime {

namespace {

const QChar kRouteSeparator(0x1f);
constexpr int kRouteStoreVersion = 3;

}  // namespace

bool InputRouteStore::load(const QString& path) {
    path_ = path;
    lastError_.clear();
    routes_.clear();

    QFile file(path_);
    if (!file.exists()) {
        return true;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        lastError_ = QStringLiteral("无法打开输入路径记录：%1")
                         .arg(file.errorString());
        return false;
    }

    QJsonParseError parseError;
    const auto document =
        QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError ||
        !document.isObject()) {
        lastError_ = QStringLiteral("输入路径记录 JSON 无效：%1")
                         .arg(parseError.errorString());
        return false;
    }

    const auto root = document.object();
    selectionSequence_ = std::max<qint64>(
        0, static_cast<qint64>(
               root.value(QStringLiteral("selectionSequence")).toDouble()));
    const auto routeArray =
        root.value(QStringLiteral("routes")).toArray();
    QHash<QString, InputRouteStats> loaded;
    QSet<QString> seenKeys;
    for (const auto& value : routeArray) {
        if (!value.isObject()) {
            continue;
        }

        const auto object = value.toObject();
        InputRouteStats stats;
        stats.text =
            object.value(QStringLiteral("text")).toString().trimmed();
        stats.pinyin = canonicalPinyin(
            object.value(QStringLiteral("pinyin")).toString());
        stats.rawInput = canonicalRawInput(
            object.value(QStringLiteral("raw")).toString());
        stats.selectionCount = std::max(
            0, object.value(QStringLiteral("selections")).toInt());
        stats.selectionCountOffset = std::clamp(
            object.value(QStringLiteral("selectionOffset")).toInt(),
            -kSelectionCountOffsetLimit, kSelectionCountOffsetLimit);
        stats.lastSelectedMs = static_cast<qint64>(
            object.value(QStringLiteral("lastSelected")).toDouble());
        stats.recentUsage =
            std::max(0.0,
                     object.value(QStringLiteral("recentUsage")).toDouble());
        stats.recentSequence = std::max<qint64>(
            0, static_cast<qint64>(
                   object.value(QStringLiteral("recentSequence")).toDouble()));
        if (stats.text.isEmpty() || stats.pinyin.isEmpty() ||
            stats.rawInput.isEmpty()) {
            continue;
        }

        const auto key = keyFor(stats.text, stats.pinyin, stats.rawInput);
        if (!seenKeys.contains(key)) {
            seenKeys.insert(key);
            loaded.insert(key, stats);
        }
    }

    routes_ = std::move(loaded);
    return true;
}

bool InputRouteStore::save() const {
    if (path_.isEmpty()) {
        lastError_ = QStringLiteral("输入路径记录路径为空。");
        return false;
    }

    QJsonArray routeArray;
    for (const auto& stats : routes_) {
        if (stats.selectionCount == 0 &&
            stats.selectionCountOffset == 0 &&
            stats.lastSelectedMs == 0) {
            continue;
        }

        QJsonObject object;
        object.insert(QStringLiteral("text"), stats.text);
        object.insert(QStringLiteral("pinyin"), stats.pinyin);
        object.insert(QStringLiteral("raw"), stats.rawInput);
        object.insert(QStringLiteral("selections"), stats.selectionCount);
        object.insert(QStringLiteral("selectionOffset"),
                      stats.selectionCountOffset);
        object.insert(QStringLiteral("lastSelected"),
                      static_cast<double>(stats.lastSelectedMs));
        object.insert(QStringLiteral("recentUsage"), stats.recentUsage);
        object.insert(QStringLiteral("recentSequence"),
                      static_cast<double>(stats.recentSequence));
        routeArray.append(object);
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), kRouteStoreVersion);
    root.insert(QStringLiteral("selectionSequence"),
                static_cast<double>(selectionSequence_));
    root.insert(QStringLiteral("routes"), routeArray);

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

bool InputRouteStore::reload() {
    return load(path_);
}

const InputRouteStats& InputRouteStore::statsForKey(
    const QString& key) const {
    const auto iterator = routes_.constFind(key);
    if (iterator == routes_.cend()) {
        return emptyStats_;
    }
    return iterator.value();
}

const QHash<QString, InputRouteStats>& InputRouteStore::allStats() const {
    return routes_;
}

qint64 InputRouteStore::selectionSequence() const {
    return selectionSequence_;
}

qint64 InputRouteStore::advanceSelectionSequence() {
    return ++selectionSequence_;
}

void InputRouteStore::recordSelection(const QString& text,
                                      const QString& pinyin,
                                      const QString& rawInput,
                                      qint64 selectedAtMs,
                                      qint64 selectionSequence) {
    const auto cleanText = text.trimmed();
    const auto cleanPinyin = canonicalPinyin(pinyin);
    const auto cleanRawInput = canonicalRawInput(rawInput);
    if (cleanText.isEmpty() || cleanPinyin.isEmpty() ||
        cleanRawInput.isEmpty()) {
        return;
    }

    const auto key = keyFor(cleanText, cleanPinyin, cleanRawInput);
    auto& stats = routes_[key];
    stats.text = cleanText;
    stats.pinyin = cleanPinyin;
    stats.rawInput = cleanRawInput;
    ++stats.selectionCount;
    stats.lastSelectedMs = selectedAtMs;
    stats.recentUsage =
        decayedRecentUsage(stats.recentUsage, stats.recentSequence,
                           selectionSequence) +
        1.0;
    stats.recentSequence = selectionSequence;
}

bool InputRouteStore::setSelectionCountOffset(const QString& key,
                                              int offset) {
    const auto iterator = routes_.find(key);
    if (iterator == routes_.end()) {
        return false;
    }
    iterator->selectionCountOffset =
        std::clamp(offset, -kSelectionCountOffsetLimit,
                   kSelectionCountOffsetLimit);
    return true;
}

QString InputRouteStore::keyFor(const QString& text,
                                const QString& pinyin,
                                const QString& rawInput) {
    return text.trimmed() + kRouteSeparator +
           canonicalPinyin(pinyin) + kRouteSeparator +
           canonicalRawInput(rawInput);
}

const QString& InputRouteStore::path() const {
    return path_;
}

QString InputRouteStore::lastError() const {
    return lastError_;
}

QString InputRouteStore::canonicalPinyin(const QString& value) {
    QStringList syllables;
    QString current;
    for (const QChar character : value) {
        if (character.isLetterOrNumber()) {
            current.append(character.toLower());
            continue;
        }
        if (!current.isEmpty()) {
            syllables.append(current);
            current.clear();
        }
    }
    if (!current.isEmpty()) {
        syllables.append(current);
    }
    return syllables.join(QLatin1Char('\''));
}

QString InputRouteStore::canonicalRawInput(const QString& value) {
    QString normalized;
    normalized.reserve(value.size());
    for (const QChar character : value) {
        if (character.isLetterOrNumber()) {
            normalized.append(character.toLower());
        }
    }
    return normalized;
}

}  // namespace private_ime
