#include "core/UserPreferenceStore.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace private_ime {

bool UserPreferenceStore::load(const QString& path) {
    path_ = path;
    lastError_.clear();
    stats_.clear();

    QFile file(path_);
    if (!file.exists()) {
        return true;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        lastError_ = file.errorString();
        return false;
    }

    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        lastError_ = parseError.errorString();
        return false;
    }

    const auto candidatesObject =
        document.object().value(QStringLiteral("candidates")).toObject();
    for (auto iterator = candidatesObject.begin(); iterator != candidatesObject.end(); ++iterator) {
        const auto value = iterator.value().toObject();
        UserCandidateStats stats;
        stats.selectionCount = value.value(QStringLiteral("selections")).toInt();
        stats.rejectionCount = value.value(QStringLiteral("rejections")).toInt();
        stats.lastSelectedMs = static_cast<qint64>(
            value.value(QStringLiteral("lastSelected")).toDouble());
        stats_[iterator.key()] = stats;
    }
    return true;
}

bool UserPreferenceStore::save() const {
    QJsonObject candidatesObject;
    for (auto iterator = stats_.begin(); iterator != stats_.end(); ++iterator) {
        const auto& stats = iterator.value();
        if (stats.selectionCount == 0 && stats.rejectionCount == 0 &&
            stats.lastSelectedMs == 0) {
            continue;
        }

        QJsonObject object;
        object.insert(QStringLiteral("selections"), stats.selectionCount);
        object.insert(QStringLiteral("rejections"), stats.rejectionCount);
        object.insert(QStringLiteral("lastSelected"), static_cast<double>(stats.lastSelectedMs));
        candidatesObject.insert(iterator.key(), object);
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("candidates"), candidatesObject);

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

const UserCandidateStats& UserPreferenceStore::statsFor(const QString& text) const {
    const auto iterator = stats_.constFind(text);
    if (iterator == stats_.cend()) {
        return emptyStats_;
    }
    return iterator.value();
}

UserCandidateStats& UserPreferenceStore::mutableStatsFor(const QString& text) {
    return stats_[text];
}

void UserPreferenceStore::recordSelection(const QString& text, qint64 selectedAtMs) {
    auto& stats = stats_[text];
    ++stats.selectionCount;
    stats.lastSelectedMs = selectedAtMs;
}

void UserPreferenceStore::recordRejection(const QString& text) {
    ++stats_[text].rejectionCount;
}

const QHash<QString, UserCandidateStats>& UserPreferenceStore::allStats() const {
    return stats_;
}

const QString& UserPreferenceStore::path() const {
    return path_;
}

QString UserPreferenceStore::lastError() const {
    return lastError_;
}

}  // namespace private_ime

