#include "core/RankingEngine.h"

#include <QDateTime>
#include <QHash>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

namespace private_ime {

namespace {

constexpr double kSelectionScorePerDoubling = 25.0;
constexpr double kRouteScorePerDoubling = 50.0;
constexpr double kGlobalRecentScorePerUsage = 80.0;
constexpr double kRouteRecentScorePerUsage = 120.0;
constexpr double kCutAtInputEndBonus = 110.0;
constexpr double kConsumedCharacterBonus = 2.0;
constexpr double kCompletedSyllableBonus = 24.0;
constexpr double kCompleteCompositionBonus = 150.0;
constexpr double kMissingLetterPenalty = 6.0;
constexpr double kAdditionalSyllablePenalty = 8.0;
constexpr double kPresentationBandPenalty = 20.0;
constexpr double kPhraseCompletionFixedPenalty = 20.0;
constexpr double kPhraseCompletionSyllablePenalty = 15.0;
constexpr double kPhraseCompletionLetterPenalty = 2.0;
constexpr double kContinuationScorePerDoubling = 25.0;
constexpr double kContinuationRecentScorePerUsage = 120.0;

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
                        int routeSelectionCount,
                        double globalRecentUsage,
                        double routeRecentUsage) {
    const auto boundedSelections = std::max(0, selectionCount);
    const auto boundedRouteSelections =
        std::max(0, routeSelectionCount);
    return static_cast<double>(basePriority) +
           std::log2(1.0 + static_cast<double>(boundedSelections)) *
               kSelectionScorePerDoubling +
           std::log2(1.0 + static_cast<double>(boundedRouteSelections)) *
               kRouteScorePerDoubling +
           std::max(0.0, globalRecentUsage) *
               kGlobalRecentScorePerUsage +
           std::max(0.0, routeRecentUsage) *
               kRouteRecentScorePerUsage;
}

struct MatchBiasDetails {
    double cutAtInputEndBonus = 0.0;
    int trailingInputLength = 0;
    double trailingInputPenalty = 0.0;
    double completeCompositionBonus = 0.0;
    double consumedCharacterBonus = 0.0;
    double completedSyllableBonus = 0.0;
    double missingLetterPenalty = 0.0;
    double additionalSyllablePenalty = 0.0;
    int completionSyllableCount = 0;
    int completionLetterCount = 0;
    double completionFixedPenalty = 0.0;
    double completionSyllablePenalty = 0.0;
    double completionLetterPenalty = 0.0;
    int presentationBand = 0;
    double presentationBandPenalty = 0.0;
    double total = 0.0;
};

MatchBiasDetails matchBiasDetails(const RankedCandidate& candidate,
                                 int inputLength,
                                 double trailingInputPenaltyPerCharacter) {
    const bool consumesAll =
        candidate.consumedRawLength == inputLength;
    const bool completesEverySyllable =
        candidate.syllableCount > 0 &&
        candidate.completedSyllableCount == candidate.syllableCount &&
        candidate.missingLetterCount == 0;

    MatchBiasDetails details;
    details.cutAtInputEndBonus =
        consumesAll ? kCutAtInputEndBonus : 0.0;
    details.trailingInputLength =
        std::max(0, inputLength - candidate.consumedRawLength);
    details.trailingInputPenalty =
        -static_cast<double>(details.trailingInputLength) *
        trailingInputPenaltyPerCharacter;
    details.completeCompositionBonus =
        !candidate.isCompletion && consumesAll && completesEverySyllable
            ? kCompleteCompositionBonus
            : 0.0;
    details.consumedCharacterBonus =
        static_cast<double>(candidate.consumedRawLength) *
        kConsumedCharacterBonus;
    details.completedSyllableBonus =
        static_cast<double>(candidate.completedSyllableCount) *
        kCompletedSyllableBonus;
    details.missingLetterPenalty =
        -static_cast<double>(candidate.missingLetterCount) *
        kMissingLetterPenalty;
    details.additionalSyllablePenalty =
        -static_cast<double>(
            std::max(0, candidate.syllableCount - 1)) *
        kAdditionalSyllablePenalty;
    details.completionSyllableCount =
        candidate.isCompletion ? candidate.completionSyllableCount : 0;
    details.completionLetterCount =
        candidate.isCompletion ? candidate.completionLetterCount : 0;
    details.completionFixedPenalty =
        candidate.isCompletion ? -kPhraseCompletionFixedPenalty : 0.0;
    details.completionSyllablePenalty =
        -static_cast<double>(details.completionSyllableCount) *
        kPhraseCompletionSyllablePenalty;
    details.completionLetterPenalty =
        -static_cast<double>(details.completionLetterCount) *
        kPhraseCompletionLetterPenalty;
    details.presentationBand = candidatePresentationBand(candidate);
    details.presentationBandPenalty =
        -static_cast<double>(details.presentationBand) *
        kPresentationBandPenalty;
    details.total =
        details.cutAtInputEndBonus + details.trailingInputPenalty +
        details.completeCompositionBonus +
        details.consumedCharacterBonus +
        details.completedSyllableBonus + details.missingLetterPenalty +
        details.additionalSyllablePenalty +
        details.completionFixedPenalty +
        details.completionSyllablePenalty +
        details.completionLetterPenalty +
        details.presentationBandPenalty;
    return details;
}

void populateRankingBreakdown(RankedCandidate& candidate, int inputLength,
                              double trailingInputPenaltyPerCharacter) {
    auto& breakdown = candidate.breakdown;
    breakdown.basePriority =
        static_cast<double>(candidate.definition.basePriority);
    breakdown.globalRawSelectionCount =
        std::max(0, candidate.selectionCountRaw);
    breakdown.globalSelectionOffset = candidate.selectionCountOffset;
    breakdown.globalSelectionCount =
        std::max(0, candidate.selectionCount);
    breakdown.globalSelectionScore =
        std::log2(1.0 +
                  static_cast<double>(breakdown.globalSelectionCount)) *
        kSelectionScorePerDoubling;
    breakdown.routeRawSelectionCount =
        std::max(0, candidate.routeSelectionCountRaw);
    breakdown.routeSelectionOffset =
        candidate.routeSelectionCountOffset;
    breakdown.routeSelectionCount =
        std::max(0, candidate.routeSelectionCount);
    breakdown.routeSelectionScore =
        std::log2(1.0 +
                  static_cast<double>(breakdown.routeSelectionCount)) *
        kRouteScorePerDoubling;
    breakdown.globalRecentUsage =
        std::max(0.0, candidate.globalRecentUsage);
    breakdown.globalRecentScore =
        breakdown.globalRecentUsage * kGlobalRecentScorePerUsage;
    breakdown.routeRecentUsage =
        std::max(0.0, candidate.routeRecentUsage);
    breakdown.routeRecentScore =
        breakdown.routeRecentUsage * kRouteRecentScorePerUsage;
    breakdown.userScore =
        breakdown.basePriority + breakdown.globalSelectionScore +
        breakdown.routeRecentScore + breakdown.routeSelectionScore +
        breakdown.globalRecentScore;

    const auto match = matchBiasDetails(
        candidate, inputLength, trailingInputPenaltyPerCharacter);
    breakdown.cutAtInputEndBonus = match.cutAtInputEndBonus;
    breakdown.trailingInputLength = match.trailingInputLength;
    breakdown.trailingInputPenalty = match.trailingInputPenalty;
    breakdown.completeCompositionBonus = match.completeCompositionBonus;
    breakdown.consumedCharacterBonus = match.consumedCharacterBonus;
    breakdown.completedSyllableBonus = match.completedSyllableBonus;
    breakdown.missingLetterPenalty = match.missingLetterPenalty;
    breakdown.additionalSyllablePenalty =
        match.additionalSyllablePenalty;
    breakdown.completionSyllableCount = match.completionSyllableCount;
    breakdown.completionLetterCount = match.completionLetterCount;
    breakdown.completionFixedPenalty = match.completionFixedPenalty;
    breakdown.completionSyllablePenalty =
        match.completionSyllablePenalty;
    breakdown.completionLetterPenalty =
        match.completionLetterPenalty;
    breakdown.presentationBand = match.presentationBand;
    breakdown.presentationBandPenalty = match.presentationBandPenalty;
    breakdown.matchBias = match.total;
    breakdown.totalScore = breakdown.userScore + breakdown.matchBias;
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

struct PhraseCompletionMatch {
    bool matched = false;
    int consumedRawLength = 0;
    int completedSyllableCount = 0;
    int missingLetterCount = 0;
    int completionSyllableCount = 0;
    int completionLetterCount = 0;
};

PhraseCompletionMatch bestPhraseCompletionAlignment(
    const QStringList& syllables, const QString& input,
    SegmentTransformCache& transforms, bool allowLongRawSegments) {
    if (syllables.isEmpty() || input.isEmpty()) {
        return {};
    }

    struct CompletionPath {
        bool matched = false;
        int matchedSyllableCount = 0;
        int completedSyllableCount = 0;
        int missingLetterCount = 0;
        int matchedTargetLetterCount = 0;
    };

    const int inputLength = static_cast<int>(input.size());
    int totalTargetLetterCount = 0;
    for (const auto& syllable : syllables) {
        totalTargetLetterCount += static_cast<int>(syllable.size());
    }

    QVector<CompletionPath> reachable(inputLength + 1);
    reachable[0].matched = true;
    PhraseCompletionMatch best;
    for (int syllableIndex = 0; syllableIndex < syllables.size();
         ++syllableIndex) {
        const auto& syllable = syllables.at(syllableIndex);
        const int syllableLength = static_cast<int>(syllable.size());
        QVector<CompletionPath> next(inputLength + 1);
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
                    CompletionPath candidate = reachable.at(position);
                    candidate.matched = true;
                    ++candidate.matchedSyllableCount;
                    candidate.completedSyllableCount +=
                        transformed.size() == syllableLength ? 1 : 0;
                    candidate.missingLetterCount +=
                        syllableLength - transformed.size();
                    candidate.matchedTargetLetterCount +=
                        static_cast<int>(transformed.size());

                    auto& target = next[position + length];
                    if (!target.matched ||
                        candidate.completedSyllableCount >
                            target.completedSyllableCount ||
                        (candidate.completedSyllableCount ==
                             target.completedSyllableCount &&
                         candidate.missingLetterCount <
                             target.missingLetterCount) ||
                        (candidate.completedSyllableCount ==
                             target.completedSyllableCount &&
                         candidate.missingLetterCount ==
                             target.missingLetterCount &&
                         candidate.matchedTargetLetterCount >
                             target.matchedTargetLetterCount)) {
                        target = candidate;
                    }
                }
            }
        }
        reachable = std::move(next);

        const auto& terminal = reachable.at(inputLength);
        if (!terminal.matched) {
            continue;
        }

        const int completionLetterCount =
            totalTargetLetterCount - terminal.matchedTargetLetterCount;
        if (completionLetterCount <= 0) {
            continue;
        }

        PhraseCompletionMatch candidate;
        candidate.matched = true;
        candidate.consumedRawLength = inputLength;
        candidate.completedSyllableCount =
            terminal.completedSyllableCount;
        candidate.missingLetterCount = terminal.missingLetterCount;
        candidate.completionSyllableCount =
            static_cast<int>(syllables.size()) -
            terminal.matchedSyllableCount;
        candidate.completionLetterCount = completionLetterCount;

        const int candidatePenalty =
            candidate.completionSyllableCount *
                static_cast<int>(kPhraseCompletionSyllablePenalty) +
            candidate.completionLetterCount *
                static_cast<int>(kPhraseCompletionLetterPenalty);
        const int bestPenalty =
            best.completionSyllableCount *
                static_cast<int>(kPhraseCompletionSyllablePenalty) +
            best.completionLetterCount *
                static_cast<int>(kPhraseCompletionLetterPenalty);
        if (!best.matched || candidatePenalty < bestPenalty ||
            (candidatePenalty == bestPenalty &&
             candidate.completionSyllableCount <
                 best.completionSyllableCount) ||
            (candidatePenalty == bestPenalty &&
             candidate.completionSyllableCount ==
                 best.completionSyllableCount &&
             candidate.completedSyllableCount >
                 best.completedSyllableCount)) {
            best = candidate;
        }
    }
    return best;
}

bool betterCharacterVariant(const RankedCandidate& candidate,
                            const RankedCandidate& current,
                            int inputLength) {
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
    if (candidate.completedSyllableCount !=
        current.completedSyllableCount) {
        return candidate.completedSyllableCount >
               current.completedSyllableCount;
    }
    if (candidate.missingLetterCount != current.missingLetterCount) {
        return candidate.missingLetterCount <
               current.missingLetterCount;
    }
    if (std::abs(candidate.score - current.score) > 0.0001) {
        return candidate.score > current.score;
    }
    if (candidate.definition.basePriority !=
        current.definition.basePriority) {
        return candidate.definition.basePriority >
               current.definition.basePriority;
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

void RankingEngine::setTrailingInputPenaltyPerCharacter(double value) {
    trailingInputPenaltyPerCharacter_ =
        std::isfinite(value) ? std::clamp(value, 0.0, 1000.0) : 50.0;
}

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

        const auto& stats =
            preferences_.statsFor(candidate.text, candidate.pinyin);
        const int globalSelectionCount = effectiveSelectionCount(
            stats.selectionCount, stats.selectionCountOffset);
        double score = matchingScore;
        score += static_cast<double>(candidate.basePriority) * 2.0;
        score += std::log1p(static_cast<double>(globalSelectionCount)) * 42.0;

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
        ranked.selectionCountRaw = stats.selectionCount;
        ranked.selectionCount = globalSelectionCount;
        ranked.selectionCountOffset = stats.selectionCountOffset;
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
    qint64 nowMs, bool allowPhraseCompletion) const {
    const auto normalizedInput = normalize(rawInput);
    if (normalizedInput.isEmpty()) {
        return {};
    }
    const int inputLength =
        static_cast<int>(normalizedInput.size());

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
    const auto currentSelectionSequence = routes.selectionSequence();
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

        const auto& stats =
            preferences_.statsFor(candidate.text, candidatePinyin);
        const auto routeKey = InputRouteStore::keyFor(
            candidate.text, candidate.pinyin, normalizedInput);
        const auto& routeStats = routes.statsForKey(routeKey);
        const int globalSelectionCount = effectiveSelectionCount(
            stats.selectionCount, stats.selectionCountOffset);
        const int routeSelectionCount = effectiveSelectionCount(
            routeStats.selectionCount, routeStats.selectionCountOffset);
        const double globalRecentUsage = decayedRecentUsage(
            stats.recentUsage, stats.recentSequence,
            currentSelectionSequence);
        const double routeRecentUsage = decayedRecentUsage(
            routeStats.recentUsage, routeStats.recentSequence,
            currentSelectionSequence);
        RankedCandidate ranked;
        ranked.definition = candidate;
        ranked.kind = CandidateKind::Character;
        ranked.selectionCountRaw = stats.selectionCount;
        ranked.selectionCount = globalSelectionCount;
        ranked.selectionCountOffset = stats.selectionCountOffset;
        ranked.lastSelectedMs = stats.lastSelectedMs;
        ranked.routeSelectionCountRaw = routeStats.selectionCount;
        ranked.routeSelectionCount = routeSelectionCount;
        ranked.routeSelectionCountOffset = routeStats.selectionCountOffset;
        ranked.routeLastSelectedMs = routeStats.lastSelectedMs;
        ranked.globalRecentUsage = globalRecentUsage;
        ranked.routeRecentUsage = routeRecentUsage;
        ranked.score = userRankingScore(
            candidate.basePriority, globalSelectionCount,
            routeSelectionCount, globalRecentUsage,
            routeRecentUsage);
        ranked.consumedRawLength = alignment.consumedRawLength;
        ranked.syllableCount = 1;
        ranked.completedSyllableCount =
            alignment.completedSyllableCount;
        ranked.missingLetterCount = alignment.missingLetterCount;
        ranked.readingGroup = candidatePinyin;
        matches.append(ranked);
    }

    struct PhraseAlignmentCache {
        QStringList syllables;
        SyllablePrefixMatch alignment;
        PhraseCompletionMatch completion;
    };
    QHash<QString, PhraseAlignmentCache> phraseAlignmentCache;
    for (const int phraseIndex :
         phrases.phraseIndicesForInitials(possibleInitials)) {
        const auto& phrase = phrases.phrases().at(phraseIndex);
        const auto& phrasePinyin =
            phrases.normalizedPinyinAt(phraseIndex);
        if (phrasePinyin.isEmpty() ||
            !possibleInitials.contains(phrasePinyin.front())) {
            continue;
        }

        auto cacheIterator =
            phraseAlignmentCache.find(phrase.pinyin);
        if (cacheIterator == phraseAlignmentCache.end()) {
            PhraseAlignmentCache cache;
            cache.syllables = pinyinSyllables(phrase.pinyin);
            const auto alignments = collectSyllablePrefixAlignments(
                cache.syllables, normalizedInput, transforms,
                allowLongRawSegments);
            cache.alignment = bestSyllablePrefixAlignment(
                alignments, inputLength);
            if (!cache.alignment.matched && allowPhraseCompletion) {
                cache.completion = bestPhraseCompletionAlignment(
                    cache.syllables, normalizedInput, transforms,
                    allowLongRawSegments);
            }
            cacheIterator =
                phraseAlignmentCache.insert(phrase.pinyin, cache);
        }
        const auto& phraseSyllables = cacheIterator->syllables;
        const auto& alignment = cacheIterator->alignment;
        const auto& completion = cacheIterator->completion;
        if (!alignment.matched && !completion.matched) {
            continue;
        }

        RankedCandidate ranked;
        const auto routeKey = InputRouteStore::keyFor(
            phrase.text, phrase.pinyin, normalizedInput);
        const auto& routeStats = routes.statsForKey(routeKey);
        const int globalSelectionCount = effectiveSelectionCount(
            phrase.selectionCount, phrase.selectionCountOffset);
        const int routeSelectionCount = effectiveSelectionCount(
            routeStats.selectionCount, routeStats.selectionCountOffset);
        const double globalRecentUsage = decayedRecentUsage(
            phrase.recentUsage, phrase.recentSequence,
            currentSelectionSequence);
        const double routeRecentUsage = decayedRecentUsage(
            routeStats.recentUsage, routeStats.recentSequence,
            currentSelectionSequence);
        ranked.definition.text = phrase.text;
        ranked.definition.pinyin = phrase.pinyin;
        ranked.definition.basePriority = phrase.basePriority;
        ranked.definition.standardLevel = 0;
        ranked.kind = CandidateKind::UserPhrase;
        ranked.selectionCountRaw = phrase.selectionCount;
        ranked.selectionCount = globalSelectionCount;
        ranked.selectionCountOffset = phrase.selectionCountOffset;
        ranked.lastSelectedMs = phrase.lastSelectedMs;
        ranked.routeSelectionCountRaw = routeStats.selectionCount;
        ranked.routeSelectionCount = routeSelectionCount;
        ranked.routeSelectionCountOffset = routeStats.selectionCountOffset;
        ranked.routeLastSelectedMs = routeStats.lastSelectedMs;
        ranked.globalRecentUsage = globalRecentUsage;
        ranked.routeRecentUsage = routeRecentUsage;
        ranked.score = userRankingScore(
            phrase.basePriority, globalSelectionCount,
            routeSelectionCount, globalRecentUsage,
            routeRecentUsage);
        ranked.consumedRawLength =
            alignment.matched ? alignment.consumedRawLength
                              : completion.consumedRawLength;
        ranked.syllableCount = static_cast<int>(phraseSyllables.size());
        ranked.completedSyllableCount =
            alignment.matched ? alignment.completedSyllableCount
                              : completion.completedSyllableCount;
        ranked.missingLetterCount =
            alignment.matched ? alignment.missingLetterCount
                              : completion.missingLetterCount;
        ranked.isCompletion = !alignment.matched;
        ranked.completionSyllableCount =
            ranked.isCompletion ? completion.completionSyllableCount : 0;
        ranked.completionLetterCount =
            ranked.isCompletion ? completion.completionLetterCount : 0;
        ranked.readingGroup =
            phraseSyllables.isEmpty() ? phrasePinyin
                                      : phraseSyllables.first();
        matches.append(ranked);
    }

    QVector<RankedCandidate> uniqueMatches;
    uniqueMatches.reserve(matches.size());
    QHash<QString, int> characterMatchIndices;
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

    for (auto& match : uniqueMatches) {
        populateRankingBreakdown(
            match, inputLength, trailingInputPenaltyPerCharacter_);
    }

    std::stable_sort(
        uniqueMatches.begin(), uniqueMatches.end(),
        [inputLength](const auto& left, const auto& right) {
        const double leftTotalScore = left.breakdown.totalScore;
        const double rightTotalScore = right.breakdown.totalScore;
        if (std::abs(leftTotalScore - rightTotalScore) > 0.0001) {
            return leftTotalScore > rightTotalScore;
        }

        if (std::abs(left.score - right.score) > 0.0001) {
            return left.score > right.score;
        }

        const bool leftConsumesAll =
            left.consumedRawLength == inputLength;
        const bool rightConsumesAll =
            right.consumedRawLength == inputLength;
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
        if (std::abs(left.globalRecentUsage - right.globalRecentUsage) >
            0.0001) {
            return left.globalRecentUsage > right.globalRecentUsage;
        }
        if (std::abs(left.routeRecentUsage - right.routeRecentUsage) >
            0.0001) {
            return left.routeRecentUsage > right.routeRecentUsage;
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

    const bool hasRegularMatch = std::any_of(
        uniqueMatches.cbegin(), uniqueMatches.cend(),
        [](const auto& candidate) { return !candidate.isCompletion; });
    if (!hasRegularMatch) {
        uniqueMatches.clear();
    } else if (!uniqueMatches.isEmpty() &&
               uniqueMatches.first().isCompletion) {
        const auto firstRegular = std::find_if(
            uniqueMatches.begin(), uniqueMatches.end(),
            [](const auto& candidate) { return !candidate.isCompletion; });
        std::rotate(uniqueMatches.begin(), firstRegular,
                    std::next(firstRegular));
    }
    return uniqueMatches;
}

QVector<SuffixSuggestion> RankingEngine::rankSuffixSuggestions(
    const QString& baseText, const UserPhraseStore& phrases,
    qint64 currentSelectionSequence) const {
    const auto cleanBase = baseText.trimmed();
    if (cleanBase.size() < 2) {
        return {};
    }

    QHash<QString, SuffixSuggestion> bySuffix;
    for (const int phraseIndex :
         phrases.phraseIndicesWithPrefix(cleanBase, true)) {
        const auto& phrase = phrases.phrases().at(phraseIndex);
        SuffixSuggestion suggestion;
        suggestion.kind = SuggestionKind::Suffix;
        suggestion.fromText = cleanBase;
        suggestion.suffix = phrase.text.mid(cleanBase.size());
        suggestion.phraseText = phrase.text;
        suggestion.pinyin = phrase.pinyin;
        suggestion.basePriority = phrase.basePriority;
        const int globalSelectionCount = effectiveSelectionCount(
            phrase.selectionCount, phrase.selectionCountOffset);
        suggestion.selectionCount = globalSelectionCount;
        suggestion.lastSelectedMs = phrase.lastSelectedMs;
        suggestion.recentUsage = decayedRecentUsage(
            phrase.recentUsage, phrase.recentSequence,
            currentSelectionSequence);
        suggestion.score =
            static_cast<double>(phrase.basePriority) +
            std::log2(1.0 +
                      static_cast<double>(
                          globalSelectionCount)) *
                kSelectionScorePerDoubling +
            suggestion.recentUsage * kGlobalRecentScorePerUsage;

        auto iterator = bySuffix.find(suggestion.suffix);
        if (iterator == bySuffix.end() ||
            suggestion.score > iterator->score) {
            bySuffix.insert(suggestion.suffix, suggestion);
        }
    }

    QVector<SuffixSuggestion> suggestions;
    suggestions.reserve(bySuffix.size());
    for (auto iterator = bySuffix.cbegin();
         iterator != bySuffix.cend(); ++iterator) {
        suggestions.append(iterator.value());
    }
    std::stable_sort(
        suggestions.begin(), suggestions.end(),
        [](const auto& left, const auto& right) {
            if (std::abs(left.score - right.score) > 0.0001) {
                return left.score > right.score;
            }
            if (left.selectionCount != right.selectionCount) {
                return left.selectionCount > right.selectionCount;
            }
            if (left.basePriority != right.basePriority) {
                return left.basePriority > right.basePriority;
            }
            return left.suffix < right.suffix;
        });
    return suggestions;
}

QVector<SuffixSuggestion> RankingEngine::rankContinuationSuggestions(
    const QString& fromText, const ContinuationStore& continuations,
    qint64 currentSelectionSequence) const {
    const auto cleanFrom = fromText.trimmed();
    if (cleanFrom.isEmpty()) {
        return {};
    }

    QVector<SuffixSuggestion> suggestions;
    const auto pairs = continuations.pairsFor(cleanFrom);
    suggestions.reserve(pairs.size());
    for (const auto& pair : pairs) {
        const auto recentUsage = decayedRecentUsage(
            pair.recentUsage, pair.recentSequence,
            currentSelectionSequence);
        SuffixSuggestion suggestion;
        suggestion.kind = SuggestionKind::Continuation;
        suggestion.fromText = cleanFrom;
        suggestion.suffix = pair.toText;
        suggestion.phraseText = pair.toText;
        suggestion.basePriority = kDefaultUserPhraseBasePriority;
        suggestion.selectionCount = pair.selectionCount;
        suggestion.lastSelectedMs = pair.lastSelectedMs;
        suggestion.recentUsage = recentUsage;
        suggestion.score =
            static_cast<double>(kDefaultUserPhraseBasePriority) +
            std::log2(
                1.0 + static_cast<double>(
                          std::max(0, pair.selectionCount))) *
                kContinuationScorePerDoubling +
            recentUsage * kContinuationRecentScorePerUsage;
        suggestions.append(suggestion);
    }

    std::stable_sort(
        suggestions.begin(), suggestions.end(),
        [](const auto& left, const auto& right) {
            if (std::abs(left.score - right.score) > 0.0001) {
                return left.score > right.score;
            }
            if (std::abs(left.recentUsage - right.recentUsage) > 0.0001) {
                return left.recentUsage > right.recentUsage;
            }
            if (left.lastSelectedMs != right.lastSelectedMs) {
                return left.lastSelectedMs > right.lastSelectedMs;
            }
            return left.suffix < right.suffix;
        });
    return suggestions;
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

    const auto& stats =
        preferences_.statsFor(candidate.text, candidate.pinyin);
    const int globalSelectionCount = effectiveSelectionCount(
        stats.selectionCount, stats.selectionCountOffset);
    double score = matching + static_cast<double>(candidate.basePriority) * 2.0;
    score += std::log1p(static_cast<double>(globalSelectionCount)) * 42.0;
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

