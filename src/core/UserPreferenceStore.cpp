#include "core/UserPreferenceStore.h"

#include "core/CandidateRepository.h"
#include "core/InputRouteStore.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStringList>

#include <algorithm>

namespace private_ime {

namespace {

const QChar kStatsSeparator(0x1f);
constexpr int kPreferenceStoreVersion = 4;

UserCandidateStats statsFromJson(const QJsonObject& value) {
    UserCandidateStats stats;
    stats.selectionCount =
        std::max(0, value.value(QStringLiteral("selections")).toInt());
    stats.selectionCountOffset = std::clamp(
        value.value(QStringLiteral("selectionOffset")).toInt(),
        -kSelectionCountOffsetLimit, kSelectionCountOffsetLimit);
    stats.rejectionCount =
        std::max(0, value.value(QStringLiteral("rejections")).toInt());
    stats.lastSelectedMs = static_cast<qint64>(
        value.value(QStringLiteral("lastSelected")).toDouble());
    stats.recentUsage =
        std::max(0.0, value.value(QStringLiteral("recentUsage")).toDouble());
    stats.recentSequence = std::max<qint64>(
        0, static_cast<qint64>(
               value.value(QStringLiteral("recentSequence")).toDouble()));
    return stats;
}

struct ReadingAggregate {
    qint64 selectionCount = 0;
    qint64 lastSelectedMs = 0;
};

}  // namespace

bool UserPreferenceStore::load(const QString& path) {
    path_ = path;
    lastError_.clear();
    stats_.clear();
    legacyStats_.clear();
    legacyFileLoaded_ = false;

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

    const auto root = document.object();
    const int version = root.value(QStringLiteral("version")).toInt(1);
    const auto candidatesValue =
        root.value(QStringLiteral("candidates")).toObject();
    if (version >= 2) {
        for (auto textIterator = candidatesValue.begin();
             textIterator != candidatesValue.end(); ++textIterator) {
            const auto readings = textIterator.value().toObject();
            for (auto readingIterator = readings.begin();
                 readingIterator != readings.end(); ++readingIterator) {
                stats_.insert(
                    statsKey(textIterator.key(), readingIterator.key()),
                    statsFromJson(readingIterator.value().toObject()));
            }
        }
        return true;
    }

    for (auto iterator = candidatesValue.begin();
         iterator != candidatesValue.end(); ++iterator) {
        legacyStats_.insert(iterator.key(),
                            statsFromJson(iterator.value().toObject()));
    }
    legacyFileLoaded_ = !legacyStats_.isEmpty();
    return true;
}

bool UserPreferenceStore::save() const {
    if (path_.isEmpty()) {
        lastError_ = QStringLiteral("学习记录路径为空。");
        return false;
    }

    if (legacyFileLoaded_ && QFile::exists(path_)) {
        const auto backupPath = path_ + QStringLiteral(".v1.bak");
        if (!QFile::exists(backupPath) &&
            !QFile::copy(path_, backupPath)) {
            lastError_ = QStringLiteral("无法备份旧学习记录：%1")
                             .arg(backupPath);
            return false;
        }
    }

    QJsonObject candidatesObject;
    for (auto iterator = stats_.begin(); iterator != stats_.end(); ++iterator) {
        const auto& stats = iterator.value();
        if (stats.selectionCount == 0 &&
            stats.selectionCountOffset == 0 &&
            stats.rejectionCount == 0 &&
            stats.lastSelectedMs == 0 && stats.recentUsage <= 0.0) {
            continue;
        }

        const int separatorIndex =
            iterator.key().lastIndexOf(kStatsSeparator);
        if (separatorIndex < 0) {
            continue;
        }
        const auto text = iterator.key().left(separatorIndex);
        const auto pinyin = iterator.key().mid(separatorIndex + 1);
        if (text.isEmpty()) {
            continue;
        }

        QJsonObject object;
        object.insert(QStringLiteral("selections"), stats.selectionCount);
        object.insert(QStringLiteral("selectionOffset"),
                      stats.selectionCountOffset);
        object.insert(QStringLiteral("rejections"), stats.rejectionCount);
        object.insert(QStringLiteral("lastSelected"),
                      static_cast<double>(stats.lastSelectedMs));
        object.insert(QStringLiteral("recentUsage"), stats.recentUsage);
        object.insert(QStringLiteral("recentSequence"),
                      static_cast<double>(stats.recentSequence));

        auto readings = candidatesObject.value(text).toObject();
        readings.insert(pinyin, object);
        candidatesObject.insert(text, readings);
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), kPreferenceStoreVersion);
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

const UserCandidateStats& UserPreferenceStore::statsFor(
    const QString& text) const {
    return statsFor(text, QString());
}

const UserCandidateStats& UserPreferenceStore::statsFor(
    const QString& text, const QString& pinyin) const {
    const auto iterator = stats_.constFind(statsKey(text, pinyin));
    if (iterator == stats_.cend()) {
        return emptyStats_;
    }
    return iterator.value();
}

UserCandidateStats& UserPreferenceStore::mutableStatsFor(
    const QString& text) {
    return stats_[statsKey(text, QString())];
}

void UserPreferenceStore::recordSelection(const QString& text,
                                          qint64 selectedAtMs,
                                          qint64 selectionSequence) {
    recordSelection(text, QString(), selectedAtMs, selectionSequence);
}

void UserPreferenceStore::recordSelection(const QString& text,
                                          const QString& pinyin,
                                          qint64 selectedAtMs,
                                          qint64 selectionSequence) {
    auto& stats = stats_[statsKey(text, pinyin)];
    ++stats.selectionCount;
    stats.lastSelectedMs = selectedAtMs;
    stats.recentUsage =
        decayedRecentUsage(stats.recentUsage, stats.recentSequence,
                           selectionSequence) +
        1.0;
    stats.recentSequence = selectionSequence;
}

void UserPreferenceStore::recordRejection(const QString& text) {
    recordRejection(text, QString());
}

void UserPreferenceStore::recordRejection(const QString& text,
                                          const QString& pinyin) {
    ++stats_[statsKey(text, pinyin)].rejectionCount;
}

bool UserPreferenceStore::setSelectionCountOffset(
    const QString& text, const QString& pinyin, int offset) {
    const auto cleanText = text.trimmed();
    if (cleanText.isEmpty()) {
        return false;
    }
    stats_[statsKey(cleanText, pinyin)].selectionCountOffset =
        std::clamp(offset, -kSelectionCountOffsetLimit,
                   kSelectionCountOffsetLimit);
    return true;
}

bool UserPreferenceStore::migrateLegacyStats(
    const InputRouteStore& routes,
    const CandidateRepository& repository) {
    if (legacyStats_.isEmpty()) {
        return false;
    }

    QHash<QString, QVector<QString>> knownReadings;
    for (const auto& candidate : repository.candidates()) {
        const auto reading = canonicalPinyin(candidate.pinyin);
        if (reading.isEmpty()) {
            continue;
        }
        auto& readings = knownReadings[candidate.text.trimmed()];
        if (!readings.contains(reading)) {
            readings.append(reading);
        }
    }

    QHash<QString, QHash<QString, ReadingAggregate>> routeReadings;
    for (const auto& route : routes.allStats()) {
        const auto reading = canonicalPinyin(route.pinyin);
        if (reading.isEmpty()) {
            continue;
        }
        auto& aggregate = routeReadings[route.text][reading];
        aggregate.selectionCount += route.selectionCount;
        aggregate.lastSelectedMs =
            std::max(aggregate.lastSelectedMs, route.lastSelectedMs);
    }

    for (auto legacyIterator = legacyStats_.begin();
         legacyIterator != legacyStats_.end(); ++legacyIterator) {
        const auto text = legacyIterator.key().trimmed();
        const auto legacy = legacyIterator.value();
        if (text.isEmpty()) {
            continue;
        }

        auto aggregates = routeReadings.value(text);
        auto readings = aggregates.keys().toVector();
        if (readings.isEmpty()) {
            readings = knownReadings.value(text);
        }
        if (readings.isEmpty()) {
            continue;
        }

        std::stable_sort(
            readings.begin(), readings.end(),
            [&aggregates](const QString& left, const QString& right) {
                const auto leftCount =
                    aggregates.value(left).selectionCount;
                const auto rightCount =
                    aggregates.value(right).selectionCount;
                if (leftCount != rightCount) {
                    return leftCount > rightCount;
                }
                return left < right;
            });

        qint64 routeSelectionTotal = 0;
        for (const auto& reading : readings) {
            routeSelectionTotal +=
                aggregates.value(reading).selectionCount;
        }

        QVector<int> selectionShares(readings.size(), 0);
        if (routeSelectionTotal > 0) {
            QVector<qint64> remainders(readings.size(), 0);
            qint64 assignedSelections = 0;
            for (int index = 0; index < readings.size(); ++index) {
                const auto routeSelections =
                    aggregates.value(readings.at(index)).selectionCount;
                const auto weightedSelections =
                    static_cast<qint64>(legacy.selectionCount) *
                    routeSelections;
                selectionShares[index] = static_cast<int>(
                    weightedSelections / routeSelectionTotal);
                remainders[index] =
                    weightedSelections % routeSelectionTotal;
                assignedSelections += selectionShares.at(index);
            }

            QVector<int> remainderOrder;
            remainderOrder.reserve(readings.size());
            for (int index = 0; index < readings.size(); ++index) {
                remainderOrder.append(index);
            }
            std::stable_sort(
                remainderOrder.begin(), remainderOrder.end(),
                [&remainders](int left, int right) {
                    return remainders.at(left) > remainders.at(right);
                });

            qint64 unassignedSelections =
                legacy.selectionCount - assignedSelections;
            for (int index = 0;
                 index < unassignedSelections &&
                 index < remainderOrder.size();
                 ++index) {
                ++selectionShares[remainderOrder.at(index)];
            }
        } else {
            selectionShares[0] = legacy.selectionCount;
        }

        for (int index = 0; index < readings.size(); ++index) {
            const auto& reading = readings.at(index);
            const auto& aggregate = aggregates.value(reading);
            auto& migrated = stats_[statsKey(text, reading)];
            migrated.selectionCount += selectionShares.at(index);
            migrated.rejectionCount +=
                index == 0 ? legacy.rejectionCount : 0;
            migrated.lastSelectedMs = std::max(
                migrated.lastSelectedMs,
                aggregate.lastSelectedMs > 0
                    ? aggregate.lastSelectedMs
                    : (index == 0 ? legacy.lastSelectedMs : 0));
        }
    }

    legacyStats_.clear();
    return true;
}

const QHash<QString, UserCandidateStats>&
UserPreferenceStore::allStats() const {
    return stats_;
}

const QString& UserPreferenceStore::path() const {
    return path_;
}

QString UserPreferenceStore::lastError() const {
    return lastError_;
}

QString UserPreferenceStore::canonicalPinyin(const QString& value) {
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

QString UserPreferenceStore::statsKey(const QString& text,
                                      const QString& pinyin) {
    return text.trimmed() + kStatsSeparator + canonicalPinyin(pinyin);
}

}  // namespace private_ime
