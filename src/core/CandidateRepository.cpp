#include "core/CandidateRepository.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <algorithm>

namespace private_ime {

namespace {

QString normalizePinyin(const QString& value) {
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

bool CandidateRepository::load(const QString& path) {
    path_ = path;
    lastError_.clear();

    QFile file(path_);
    if (!file.open(QIODevice::ReadOnly)) {
        lastError_ = QStringLiteral("无法打开词库：%1").arg(file.errorString());
        candidates_.clear();
        return false;
    }

    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        lastError_ = QStringLiteral("词库 JSON 无效：%1").arg(parseError.errorString());
        candidates_.clear();
        return false;
    }

    const auto root = document.object();
    const auto candidateArray = root.value(QStringLiteral("candidates")).toArray();
    QVector<CandidateDefinition> loaded;
    loaded.reserve(candidateArray.size());

    int fallbackOrder = 0;
    for (const auto& value : candidateArray) {
        if (!value.isObject()) {
            continue;
        }

        const auto object = value.toObject();
        const auto text = object.value(QStringLiteral("text")).toString().trimmed();
        const auto pinyin = object.value(QStringLiteral("pinyin")).toString().trimmed().toLower();
        if (text.isEmpty() || pinyin.isEmpty()) {
            continue;
        }

        CandidateDefinition candidate;
        candidate.text = text;
        candidate.pinyin = pinyin;
        candidate.basePriority = std::clamp(
            object.value(QStringLiteral("priority")).toInt(50), 0, 1000);
        candidate.sortOrder = object.value(QStringLiteral("order")).toInt(fallbackOrder);
        candidate.standardLevel = std::clamp(
            object.value(QStringLiteral("standardLevel")).toInt(0), 0, 3);
        loaded.append(candidate);
        ++fallbackOrder;
    }

    if (loaded.isEmpty()) {
        lastError_ = QStringLiteral("词库中没有有效词条。");
        candidates_.clear();
        return false;
    }

    std::stable_sort(loaded.begin(), loaded.end(), [](const auto& left, const auto& right) {
        return left.sortOrder < right.sortOrder;
    });
    candidates_ = std::move(loaded);
    rebuildSearchIndex();
    return true;
}

bool CandidateRepository::save(const QString& path) const {
    QJsonArray candidateArray;
    for (int index = 0; index < candidates_.size(); ++index) {
        const auto& candidate = candidates_.at(index);

        QJsonObject object;
        object.insert(QStringLiteral("text"), candidate.text);
        object.insert(QStringLiteral("pinyin"), candidate.pinyin);
        object.insert(QStringLiteral("priority"), candidate.basePriority);
        object.insert(QStringLiteral("order"), index);
        object.insert(QStringLiteral("standardLevel"), candidate.standardLevel);
        candidateArray.append(object);
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), 3);
    root.insert(QStringLiteral("candidates"), candidateArray);

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return file.commit();
}

bool CandidateRepository::reload() {
    return load(path_);
}

const QVector<CandidateDefinition>& CandidateRepository::candidates() const {
    return candidates_;
}

const QString& CandidateRepository::path() const {
    return path_;
}

QString CandidateRepository::lastError() const {
    return lastError_;
}

void CandidateRepository::addCandidate(const CandidateDefinition& candidate) {
    CandidateDefinition copy = candidate;
    copy.sortOrder = nextSortOrder();
    copy.pinyin = copy.pinyin.trimmed().toLower();
    copy.text = copy.text.trimmed();
    copy.standardLevel = std::clamp(copy.standardLevel, 0, 3);
    candidates_.append(copy);
    rebuildSearchIndex();
}

bool CandidateRepository::updateCandidate(
    int index, const CandidateDefinition& candidate) {
    if (index < 0 || index >= candidates_.size()) {
        return false;
    }

    CandidateDefinition copy = candidate;
    copy.pinyin = copy.pinyin.trimmed().toLower();
    copy.text = copy.text.trimmed();
    copy.standardLevel = std::clamp(copy.standardLevel, 0, 3);
    if (copy.text.isEmpty() || copy.pinyin.isEmpty()) {
        return false;
    }
    candidates_[index] = copy;
    rebuildSearchIndex();
    return true;
}

bool CandidateRepository::removeCandidate(int index) {
    if (index < 0 || index >= candidates_.size()) {
        return false;
    }
    candidates_.removeAt(index);
    for (int position = 0; position < candidates_.size(); ++position) {
        candidates_[position].sortOrder = position;
    }
    rebuildSearchIndex();
    return true;
}

int CandidateRepository::nextSortOrder() const {
    int order = 0;
    for (const auto& candidate : candidates_) {
        order = std::max(order, candidate.sortOrder + 1);
    }
    return order;
}

const QVector<int>& CandidateRepository::candidateIndicesForInitial(
    QChar initial) const {
    static const QVector<int> empty;
    const auto iterator =
        candidateIndicesByInitial_.constFind(initial.toLower());
    return iterator == candidateIndicesByInitial_.cend()
               ? empty
               : iterator.value();
}

QVector<int> CandidateRepository::candidateIndicesForInitials(
    const QSet<QChar>& initials) const {
    QVector<int> indices;
    for (const auto initial : initials) {
        indices += candidateIndicesForInitial(initial);
    }
    std::sort(indices.begin(), indices.end());
    return indices;
}

const QString& CandidateRepository::normalizedPinyinAt(int index) const {
    static const QString empty;
    if (index < 0 || index >= normalizedPinyins_.size()) {
        return empty;
    }
    return normalizedPinyins_.at(index);
}

void CandidateRepository::rebuildSearchIndex() {
    normalizedPinyins_.clear();
    normalizedPinyins_.reserve(candidates_.size());
    candidateIndicesByInitial_.clear();

    for (int index = 0; index < candidates_.size(); ++index) {
        const auto normalizedPinyin =
            normalizePinyin(candidates_.at(index).pinyin);
        normalizedPinyins_.append(normalizedPinyin);
        if (!normalizedPinyin.isEmpty()) {
            candidateIndicesByInitial_[normalizedPinyin.front()].append(
                index);
        }
    }
}

}  // namespace private_ime

