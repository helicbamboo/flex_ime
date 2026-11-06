#include "core/RankingEngine.h"

#include <QDateTime>
#include <QHash>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <utility>

namespace private_ime {

namespace {

constexpr double kSelectionScorePerDoubling = 25.0;
constexpr double kRouteScorePerDoubling = 50.0;
constexpr double kCutAtInputEndBonus = 110.0;
constexpr double kTrailingInputPenaltyPerCharacter = 12.0;
constexpr double kConsumedCharacterBonus = 2.0;
constexpr double kCompletedSyllableBonus = 24.0;
constexpr double kCompleteCompositionBonus = 150.0;
constexpr double kMissingLetterPenalty = 6.0;
constexpr double kAdditionalSyllablePenalty = 8.0;
constexpr double kPresentationBandPenalty = 20.0;

int candidatePresentationBand(const RankedCandidate& candidate) {
    if (candidate.kind == CandidateKind::UserPhrase) {
        return 0;
    }
    if (candidate.definition.standardLevel == 1 ||
        candidate.definition.standardLevel == 2) {
        return 0;
    }
    if (candidate.definition.standardLevel == 3) {
        return 1;
    }
    return 2;
}

double userRankingScore(int basePriority, int selectionCount,
                        int routeSelectionCount) {
    const auto boundedSelections = std::max(0, selectionCount);
    const auto boundedRouteSelections =
        std::max(0, routeSelectionCount);
    return static_cast<double>(basePriority) +
           std::log2(1.0 + static_cast<double>(boundedSelections)) *
               kSelectionScorePerDoubling +
           std::log2(1.0 + static_cast<double>(boundedRouteSelections)) *
               kRouteScorePerDoubling;
}

double matchBias(const RankedCandidate& candidate, int inputLength) {
    const bool consumesAll =
        candidate.consumedRawLength == inputLength;
    const int trailingInputLength =
        std::max(0, inputLength - candidate.consumedRawLength);
    const bool completesEverySyllable =
        candidate.syllableCount > 0 &&
        candidate.completedSyllableCount == candidate.syllableCount &&
        candidate.missingLetterCount == 0;
    return (consumesAll ? kCutAtInputEndBonus : 0.0) -
           static_cast<double>(trailingInputLength) *
               kTrailingInputPenaltyPerCharacter +
           (consumesAll && completesEverySyllable
                ? kCompleteCompositionBonus
                : 0.0) +
           static_cast<double>(candidate.consumedRawLength) *
               kConsumedCharacterBonus +
           static_cast<double>(candidate.completedSyllableCount) *
               kCompletedSyllableBonus -
           static_cast<double>(candidate.missingLetterCount) *
               kMissingLetterPenalty -
           static_cast<double>(
               std::max(0, candidate.syllableCount - 1)) *
               kAdditionalSyllablePenalty -
           static_cast<double>(
               candidatePresentationBand(candidate)) *
               kPresentationBandPenalty;
}

QStringList pinyinSyllables(const QString& pinyin) {
    QStringList parts;
    QString current;
    for (const QChar character : pinyin) {
        if (character == QLatin1Char('\'') || character.isSpace()) {
            if (!current.isEmpty()) {
                parts.append(current);
                current.clear();
            }
            continue;
        }
        if (character.isLetterOrNumber()) {
            current.append(character.toLower());
        }
    }
    if (!current.isEmpty()) {
        parts.append(current);
    }
    return parts;
}

struct SyllablePrefixAlignment {
    bool matched = false;
    int completedSyllableCount = 0;
    int missingLetterCount = 0;
};

struct SyllablePrefixMatch {
    bool matched = false;
    int consumedRawLength = 0;
    int completedSyllableCount = 0;
    int missingLetterCount = 0;
};

class SegmentTransformCache {
public:
    SegmentTransformCache(const QString& input, const InputRuleStore& rules)
        : input_(input),
          rules_(rules),
          keyStride_(static_cast<int>(input.size()) + 1) {}

    const QStringList& variants(int position, int rawLength) {
        const int key = position * keyStride_ + rawLength;
        auto iterator = cache_.find(key);
        if (iterator == cache_.end()) {
            iterator = cache_.insert(
                key,
                rules_.variantsForSegment(
                    input_.mid(position, rawLength)));
        }
        return iterator.value();
    }

private:
    const QString& input_;
    const InputRuleStore& rules_;
    int keyStride_ = 1;
    QHash<int, QStringList> cache_;
};

QStringList transformedSyllablePrefixes(
    SegmentTransformCache& cache, int position, int rawLength,
    const QString& syllable) {
    QStringList prefixes;
    for (const auto& transformed :
         cache.variants(position, rawLength)) {
        if (!transformed.isEmpty() &&
            transformed.size() <= syllable.size() &&
            transformed == syllable.left(transformed.size())) {
            prefixes.append(transformed);
        }
    }
    return prefixes;
}

QVector<SyllablePrefixMatch> collectSyllablePrefixAlignments(
    const QStringList& syllables, const QString& input,
    SegmentTransformCache& transforms, bool allowLongRawSegments) {
    if (syllables.isEmpty() || input.isEmpty()) {
        return {};
    }

    const int inputLength = static_cast<int>(input.size());
    QVector<SyllablePrefixAlignment> reachable(inputLength + 1);
    reachable[0].matched = true;
    for (const auto& syllable : syllables) {
        QVector<SyllablePrefixAlignment> next(inputLength + 1);
        const int syllableLength = static_cast<int>(syllable.size());
        for (int position = 0; position < inputLength; ++position) {
            if (!reachable.at(position).matched) {
                continue;
            }
            const int remainingLength = inputLength - position;
            const int maxLength =
                allowLongRawSegments
                    ? remainingLength
                    : std::min(syllableLength, remainingLength);
            for (int length = 1; length <= maxLength; ++length) {
                const auto transformedPrefixes =
                    transformedSyllablePrefixes(
                        transforms, position, length, syllable);
                for (const auto& transformed : transformedPrefixes) {
                    SyllablePrefixAlignment candidate;
                    candidate.matched = true;
                    candidate.completedSyllableCount =
                        reachable.at(position).completedSyllableCount +
                        (transformed.size() == syllableLength ? 1 : 0);
                    candidate.missingLetterCount =
                        reachable.at(position).missingLetterCount +
                        syllableLength - transformed.size();

                    auto& target = next[position + length];
                    if (!target.matched ||
                        candidate.completedSyllableCount >
                            target.completedSyllableCount ||
                        (candidate.completedSyllableCount ==
                             target.completedSyllableCount &&
                         candidate.missingLetterCount <
                             target.missingLetterCount)) {
                        target = candidate;
                    }
                }
            }
        }
        reachable = std::move(next);
    }

    QVector<SyllablePrefixMatch> alignments;
    for (int consumedLength = 1; consumedLength <= inputLength;
         ++consumedLength) {
        const auto& alignment = reachable.at(consumedLength);
        if (!alignment.matched) {
            continue;
        }

        SyllablePrefixMatch match;
        match.matched = true;
        match.consumedRawLength = consumedLength;
        match.completedSyllableCount = alignment.completedSyllableCount;
        match.missingLetterCount = alignment.missingLetterCount;
        alignments.append(match);
    }
    return alignments;
}

SyllablePrefixMatch bestSyllablePrefixAlignment(
    const QVector<SyllablePrefixMatch>& alignments, int inputLength) {
    SyllablePrefixMatch best;
    for (const auto& alignment : alignments) {
        const bool consumesAll = alignment.consumedRawLength == inputLength;
        const bool bestConsumesAll =
            best.matched && best.consumedRawLength == inputLength;
        bool better = !best.matched;
        if (!better && consumesAll != bestConsumesAll) {
            better = consumesAll;
        } else if (!better &&
                   alignment.completedSyllableCount !=
                       best.completedSyllableCount) {
            better = alignment.completedSyllableCount >
                     best.completedSyllableCount;
        } else if (!better &&
                   alignment.missingLetterCount !=
                       best.missingLetterCount) {
            better = alignment.missingLetterCount <
                     best.missingLetterCount;
        } else if (!better) {
            better = alignment.consumedRawLength >
                     best.consumedRawLength;
        }
        if (better) {
            best = alignment;
        }
    }
    return best;
}

bool betterCharacterVariant(const RankedCandidate& candidate,
                            const RankedCandidate& current,
                            int inputLength) {
    if (candidate.definition.basePriority !=
        current.definition.basePriority) {
        return candidate.definition.basePriority >
               current.definition.basePriority;
    }

    const bool candidateConsumesAll =
        candidate.consumedRawLength == inputLength;
    const bool currentConsumesAll =
        current.consumedRawLength == inputLength;
    if (candidateConsumesAll != currentConsumesAll) {
        return candidateConsumesAll;
    }
    if (candidate.consumedRawLength != current.consumedRawLength) {
        return candidate.consumedRawLength >
               current.consumedRawLength;
    }
    if (std::abs(candidate.score - current.score) > 0.0001) {
        return candidate.score > current.score;
    }
    if (candidate.completedSyllableCount !=
        current.completedSyllableCount) {
        return candidate.completedSyllableCount >
               current.completedSyllableCount;
    }
    if (candidate.missingLetterCount != current.missingLetterCount) {
        return candidate.missingLetterCount <
               current.missingLetterCount;
    }
    if (candidate.selectionCount != current.selectionCount) {
        return candidate.selectionCount > current.selectionCount;
    }
    if (candidate.routeSelectionCount !=
        current.routeSelectionCount) {
        return candidate.routeSelectionCount >
               current.routeSelectionCount;
    }
    if (candidate.lastSelectedMs != current.lastSelectedMs) {
        return candidate.lastSelectedMs > current.lastSelectedMs;
    }
    if (candidate.definition.sortOrder !=
        current.definition.sortOrder) {
        return candidate.definition.sortOrder <
               current.definition.sortOrder;
    }
    return candidate.definition.pinyin <
           current.definition.pinyin;
}

}  // namespace

RankingEngine::RankingEngine(CandidateRepository& repository,
                             UserPreferenceStore& preferences)
    : repository_(repository), preferences_(preferences) {}

QVector<RankedCandidate> RankingEngine::rank(const QString& rawInput, qint64 nowMs) const {
    const auto normalizedInput = normalize(rawInput);
    if (normalizedInput.isEmpty()) {
        return {};
    }

    QVector<RankedCandidate> matches;
    matches.reserve(repository_.candidates().size());
    for (const auto& candidate : repository_.candidates()) {
        const double matchingScore = matchScore(candidate, normalizedInput);
        if (matchingScore <= 0.0) {
            continue;
        }

        const auto& stats = preferences_.statsFor(candidate.text);
        double score = matchingScore;
        score += static_cast<double>(candidate.basePriority) * 2.0;
        score += std::log1p(static_cast<double>(stats.selectionCount)) * 42.0;

        if (stats.lastSelectedMs > 0) {
            const double ageDays =
                std::max(0.0, static_cast<double>(nowMs - stats.lastSelectedMs) /
                                  static_cast<double>(24LL * 60 * 60 * 1000));
            score += 70.0 * std::exp(-ageDays / 14.0);
        }
        score -= static_cast<double>(stats.rejectionCount) * 8.0;

        RankedCandidate ranked;
        ranked.definition = candidate;
        ranked.matchScore = matchingScore;
        ranked.score = score;
        ranked.selectionCount = stats.selectionCount;
        ranked.lastSelectedMs = stats.lastSelectedMs;
        matches.append(ranked);
    }

    std::stable_sort(matches.begin(), matches.end(), [](const auto& left, const auto& right) {
        if (std::abs(left.score - right.score) > 0.0001) {
            return left.score > right.score;
        }
        if (left.definition.basePriority != right.definition.basePriority) {
            return left.definition.basePriority > right.definition.basePriority;
        }
        if (left.definition.sortOrder != right.definition.sortOrder) {
            return left.definition.sortOrder < right.definition.sortOrder;
        }
        return left.definition.text < right.definition.text;
    });

    return matches;
}

QVector<RankedCandidate> RankingEngine::rankComposition(
    const QString& rawInput, const UserPhraseStore& phrases,
    const InputRuleStore& rules, const InputRouteStore& routes,
    qint64 nowMs) const {
    const auto normalizedInput = normalize(rawInput);
    if (normalizedInput.isEmpty()) {
        return {};
    }

    QVector<RankedCandidate> matches;
    QSet<QString> seenSingleCharacters;
    const bool allowLongRawSegments = rules.hasShrinkRules();
    SegmentTransformCache transforms(normalizedInput, rules);

    QSet<QChar> possibleInitials;
    for (int length = 1; length <= normalizedInput.size(); ++length) {
        for (const auto& variant : transforms.variants(0, length)) {
            if (!variant.isEmpty()) {
                possibleInitials.insert(variant.front().toLower());
            }
        }
    }

    const auto candidateIndices =
        repository_.candidateIndicesForInitials(possibleInitials);
    matches.reserve(candidateIndices.size() + phrases.phrases().size());
    QHash<QString, SyllablePrefixMatch> alignmentCache;
    for (const int candidateIndex : candidateIndices) {
        const auto& candidate =
            repository_.candidates().at(candidateIndex);
        const auto& candidatePinyin =
            repository_.normalizedPinyinAt(candidateIndex);
        if (candidatePinyin.isEmpty()) {
            continue;
        }

        auto alignmentIterator = alignmentCache.find(candidatePinyin);
        if (alignmentIterator == alignmentCache.end()) {
            const auto alignments = collectSyllablePrefixAlignments(
                QStringList{candidatePinyin}, normalizedInput, transforms,
                allowLongRawSegments);
            alignmentIterator = alignmentCache.insert(
                candidatePinyin,
                bestSyllablePrefixAlignment(
                    alignments,
                    static_cast<int>(normalizedInput.size())));
        }
        const auto& alignment = alignmentIterator.value();
        if (!alignment.matched) {
            continue;
        }

        const auto key = candidate.text + QChar(0x1f) + candidatePinyin;
        if (seenSingleCharacters.contains(key)) {
            continue;
        }
        seenSingleCharacters.insert(key);

        const auto& stats = preferences_.statsFor(candidate.text);
        const auto routeKey = InputRouteStore::keyFor(
            candidate.text, candidate.pinyin, normalizedInput);
        const auto& routeStats = routes.statsForKey(routeKey);
        RankedCandidate ranked;
        ranked.definition = candidate;
        ranked.kind = CandidateKind::Character;
        ranked.selectionCount = stats.selectionCount;
        ranked.lastSelectedMs = stats.lastSelectedMs;
        ranked.routeSelectionCount = routeStats.selectionCount;
        ranked.routeLastSelectedMs = routeStats.lastSelectedMs;
        ranked.score = userRankingScore(
            candidate.basePriority, stats.selectionCount,
            routeStats.selectionCount);
        ranked.consumedRawLength = alignment.consumedRawLength;
        ranked.syllableCount = 1;
        ranked.completedSyllableCount =
            alignment.completedSyllableCount;
        ranked.missingLetterCount = alignment.missingLetterCount;
        ranked.readingGroup = candidatePinyin;
        matches.append(ranked);
    }

    for (const auto& phrase : phrases.phrases()) {
        const auto phrasePinyin = normalize(phrase.pinyin);
        if (phrasePinyin.isEmpty() ||
            !possibleInitials.contains(phrasePinyin.front())) {
            continue;
        }

        const auto phraseSyllables = pinyinSyllables(phrase.pinyin);
        const auto alignments = collectSyllablePrefixAlignments(
            phraseSyllables, normalizedInput, transforms,
            allowLongRawSegments);
        if (alignments.isEmpty()) {
            continue;
        }
        const auto alignment = bestSyllablePrefixAlignment(
            alignments, static_cast<int>(normalizedInput.size()));
        if (!alignment.matched) {
            continue;
        }

        RankedCandidate ranked;
        const auto routeKey = InputRouteStore::keyFor(
            phrase.text, phrase.pinyin, normalizedInput);
        const auto& routeStats = routes.statsForKey(routeKey);
        ranked.definition.text = phrase.text;
        ranked.definition.pinyin = phrase.pinyin;
        ranked.definition.basePriority = phrase.basePriority;
        ranked.definition.standardLevel = 0;
        ranked.kind = CandidateKind::UserPhrase;
        ranked.selectionCount = phrase.selectionCount;
        ranked.lastSelectedMs = phrase.lastSelectedMs;
        ranked.routeSelectionCount = routeStats.selectionCount;
        ranked.routeLastSelectedMs = routeStats.lastSelectedMs;
        ranked.score = userRankingScore(
            phrase.basePriority, phrase.selectionCount,
            routeStats.selectionCount);
        ranked.consumedRawLength = alignment.consumedRawLength;
        ranked.syllableCount = static_cast<int>(phraseSyllables.size());
        ranked.completedSyllableCount =
            alignment.completedSyllableCount;
        ranked.missingLetterCount = alignment.missingLetterCount;
        ranked.readingGroup =
            phraseSyllables.isEmpty() ? phrasePinyin
                                      : phraseSyllables.first();
        matches.append(ranked);
    }

    QVector<RankedCandidate> uniqueMatches;
    uniqueMatches.reserve(matches.size());
    QHash<QString, int> characterMatchIndices;
    const int inputLength = static_cast<int>(normalizedInput.size());
    for (auto& match : matches) {
        if (match.kind != CandidateKind::Character) {
            uniqueMatches.append(std::move(match));
            continue;
        }

        auto iterator =
            characterMatchIndices.find(match.definition.text);
        if (iterator == characterMatchIndices.end()) {
            characterMatchIndices.insert(
                match.definition.text,
                static_cast<int>(uniqueMatches.size()));
            uniqueMatches.append(std::move(match));
            continue;
        }

        auto& current = uniqueMatches[iterator.value()];
        if (betterCharacterVariant(match, current, inputLength)) {
            current = std::move(match);
        }
    }

    std::stable_sort(
        uniqueMatches.begin(), uniqueMatches.end(),
        [&normalizedInput](const auto& left, const auto& right) {
        const int inputLength =
            static_cast<int>(normalizedInput.size());
        const double leftTotalScore =
            left.score + matchBias(left, inputLength);
        const double rightTotalScore =
            right.score + matchBias(right, inputLength);
        if (std::abs(leftTotalScore - rightTotalScore) > 0.0001) {
            return leftTotalScore > rightTotalScore;
        }

        if (std::abs(left.score - right.score) > 0.0001) {
            return left.score > right.score;
        }

        const bool leftConsumesAll =
            left.consumedRawLength == normalizedInput.size();
        const bool rightConsumesAll =
            right.consumedRawLength == normalizedInput.size();
        if (leftConsumesAll != rightConsumesAll) {
            return leftConsumesAll;
        }

        if (left.consumedRawLength != right.consumedRawLength) {
            return left.consumedRawLength > right.consumedRawLength;
        }

        if (left.syllableCount != right.syllableCount) {
            return left.syllableCount < right.syllableCount;
        }
        if (left.completedSyllableCount != right.completedSyllableCount) {
            return left.completedSyllableCount > right.completedSyllableCount;
        }
        const int leftPresentationBand =
            candidatePresentationBand(left);
        const int rightPresentationBand =
            candidatePresentationBand(right);
        if (leftPresentationBand != rightPresentationBand) {
            return leftPresentationBand < rightPresentationBand;
        }
        if (left.missingLetterCount != right.missingLetterCount) {
            return left.missingLetterCount < right.missingLetterCount;
        }
        if (left.selectionCount != right.selectionCount) {
            return left.selectionCount > right.selectionCount;
        }
        if (left.routeSelectionCount != right.routeSelectionCount) {
            return left.routeSelectionCount > right.routeSelectionCount;
        }
        if (left.lastSelectedMs != right.lastSelectedMs) {
            return left.lastSelectedMs > right.lastSelectedMs;
        }
        if (left.routeLastSelectedMs != right.routeLastSelectedMs) {
            return left.routeLastSelectedMs > right.routeLastSelectedMs;
        }
        if (left.readingGroup != right.readingGroup) {
            return left.readingGroup < right.readingGroup;
        }
        if (left.definition.sortOrder != right.definition.sortOrder) {
            return left.definition.sortOrder < right.definition.sortOrder;
        }
        return left.definition.text < right.definition.text;
    });
    return uniqueMatches;
}

QVector<int> RankingEngine::syllableBoundaryOffsets(
    const QString& pinyin, const QString& rawInput, int consumedRawLength,
    const InputRuleStore& rules) {
    const auto syllables = pinyinSyllables(pinyin);
    const auto normalizedInput = normalize(rawInput);
    const int inputLength = static_cast<int>(normalizedInput.size());
    const int targetLength =
        std::clamp(consumedRawLength, 0, inputLength);
    if (syllables.isEmpty() || targetLength <= 0) {
        return {};
    }
    const bool allowLongRawSegments = rules.hasShrinkRules();
    SegmentTransformCache transforms(normalizedInput, rules);

    struct Path {
        bool matched = false;
        int completedSyllableCount = 0;
        int missingLetterCount = 0;
        QVector<int> syllableLengths;
    };

    QVector<Path> reachable(inputLength + 1);
    reachable[0].matched = true;
    for (const auto& syllable : syllables) {
        QVector<Path> next(inputLength + 1);
        const int syllableLength = static_cast<int>(syllable.size());
        for (int position = 0; position < inputLength; ++position) {
            if (!reachable.at(position).matched) {
                continue;
            }
            const int remainingLength = inputLength - position;
            const int maxLength =
                allowLongRawSegments
                    ? remainingLength
                    : std::min(syllableLength, remainingLength);
            for (int length = 1; length <= maxLength; ++length) {
                const auto transformedPrefixes =
                    transformedSyllablePrefixes(
                        transforms, position, length, syllable);
                for (const auto& transformed : transformedPrefixes) {
                    Path candidate = reachable.at(position);
                    candidate.matched = true;
                    candidate.completedSyllableCount +=
                        transformed.size() == syllableLength ? 1 : 0;
                    candidate.missingLetterCount +=
                        syllableLength - transformed.size();
                    candidate.syllableLengths.append(length);

                    auto& target = next[position + length];
                    if (!target.matched ||
                        candidate.completedSyllableCount >
                            target.completedSyllableCount ||
                        (candidate.completedSyllableCount ==
                             target.completedSyllableCount &&
                         candidate.missingLetterCount <
                             target.missingLetterCount)) {
                        target = candidate;
                    }
                }
            }
        }
        reachable = std::move(next);
    }

    const auto& path = reachable.at(targetLength);
    if (!path.matched) {
        return {};
    }

    QVector<int> boundaries;
    boundaries.reserve(std::max(
        0, static_cast<int>(path.syllableLengths.size()) - 1));
    int offset = 0;
    for (int index = 0; index + 1 < path.syllableLengths.size(); ++index) {
        offset += path.syllableLengths.at(index);
        boundaries.append(offset);
    }
    return boundaries;
}

double RankingEngine::scoreCandidate(const CandidateDefinition& candidate,
                                     const QString& rawInput,
                                     qint64 nowMs) const {
    const auto matching = matchScore(candidate, normalize(rawInput));
    if (matching <= 0.0) {
        return 0.0;
    }

    const auto& stats = preferences_.statsFor(candidate.text);
    double score = matching + static_cast<double>(candidate.basePriority) * 2.0;
    score += std::log1p(static_cast<double>(stats.selectionCount)) * 42.0;
    if (stats.lastSelectedMs > 0) {
        const double ageDays =
            std::max(0.0, static_cast<double>(nowMs - stats.lastSelectedMs) /
                              static_cast<double>(24LL * 60 * 60 * 1000));
        score += 70.0 * std::exp(-ageDays / 14.0);
    }
    score -= static_cast<double>(stats.rejectionCount) * 8.0;
    return score;
}

double RankingEngine::matchScore(const CandidateDefinition& candidate,
                                 const QString& rawInput) {
    const auto normalizedPinyin = normalize(candidate.pinyin);
    if (normalizedPinyin == rawInput) {
        return 1200.0;
    }
    if (normalizedPinyin.startsWith(rawInput)) {
        return 900.0 - std::min(
                           120.0, static_cast<double>(normalizedPinyin.size() -
                                                      rawInput.size()));
    }
    return 0.0;
}

QString RankingEngine::normalize(const QString& value) {
    QString normalized;
    normalized.reserve(value.size());
    for (const QChar character : value) {
        if (character.isLetterOrNumber()) {
            normalized.append(character.toLower());
        } else if (character == QLatin1Char('\'') || character == QLatin1Char(' ')) {
            continue;
        }
    }
    return normalized;
}

}  // namespace private_ime

