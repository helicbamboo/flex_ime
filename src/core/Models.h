#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

#include <algorithm>
#include <cmath>

namespace private_ime {

enum class CandidateKind {
    Character,
    UserPhrase,
};

enum class SuggestionKind {
    Suffix,
    Continuation,
};

struct CandidateDefinition {
    QString text;
    QString pinyin;
    int basePriority = 50;
    int sortOrder = 0;
    int standardLevel = 0;
};

struct UserCandidateStats {
    int selectionCount = 0;
    int selectionCountOffset = 0;
    int rejectionCount = 0;
    qint64 lastSelectedMs = 0;
    double recentUsage = 0.0;
    qint64 recentSequence = 0;
};

inline constexpr int kDefaultUserPhraseBasePriority = 100;
inline constexpr double kRecentUsageDecayPerSelection = 0.82;
inline constexpr int kSelectionCountOffsetLimit = 1000000;

inline double decayedRecentUsage(double recentUsage,
                                 qint64 recentSequence,
                                 qint64 currentSequence) {
    const auto elapsedSelections =
        std::max<qint64>(0, currentSequence - recentSequence);
    return std::max(0.0, recentUsage) *
           std::pow(kRecentUsageDecayPerSelection,
                    static_cast<double>(elapsedSelections));
}

inline int effectiveSelectionCount(int selectionCount, int selectionCountOffset) {
    return std::max(0, selectionCount + selectionCountOffset);
}

struct UserPhrase {
    QString text;
    QString pinyin;
    int basePriority = kDefaultUserPhraseBasePriority;
    int selectionCount = 0;
    int selectionCountOffset = 0;
    qint64 lastSelectedMs = 0;
    double recentUsage = 0.0;
    qint64 recentSequence = 0;
};

struct ContinuationPair {
    QString fromText;
    QString toText;
    int selectionCount = 0;
    qint64 lastSelectedMs = 0;
    double recentUsage = 0.0;
    qint64 recentSequence = 0;
};

struct SuffixSuggestion {
    SuggestionKind kind = SuggestionKind::Suffix;
    QString fromText;
    QString suffix;
    QString phraseText;
    QString pinyin;
    int basePriority = kDefaultUserPhraseBasePriority;
    int selectionCount = 0;
    qint64 lastSelectedMs = 0;
    double recentUsage = 0.0;
    double score = 0.0;
};

struct RankingBreakdown {
    double basePriority = 0.0;
    int globalRawSelectionCount = 0;
    int globalSelectionOffset = 0;
    int globalSelectionCount = 0;
    double globalSelectionScore = 0.0;
    double globalRecentUsage = 0.0;
    double globalRecentScore = 0.0;
    int routeRawSelectionCount = 0;
    int routeSelectionOffset = 0;
    int routeSelectionCount = 0;
    double routeSelectionScore = 0.0;
    double routeRecentUsage = 0.0;
    double routeRecentScore = 0.0;
    double userScore = 0.0;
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
    double matchBias = 0.0;
    double totalScore = 0.0;
};

struct InputRule {
    QString from;
    QString to;
    bool enabled = true;
    bool useRegex = true;
};

struct RankedCandidate {
    CandidateDefinition definition;
    CandidateKind kind = CandidateKind::Character;
    double score = 0.0;
    double matchScore = 0.0;
    int selectionCountRaw = 0;
    int selectionCount = 0;
    int selectionCountOffset = 0;
    qint64 lastSelectedMs = 0;
    double globalRecentUsage = 0.0;
    int routeSelectionCountRaw = 0;
    int routeSelectionCount = 0;
    int routeSelectionCountOffset = 0;
    qint64 routeLastSelectedMs = 0;
    double routeRecentUsage = 0.0;
    int consumedRawLength = 0;
    int syllableCount = 1;
    int completedSyllableCount = 0;
    int missingLetterCount = 0;
    bool isCompletion = false;
    int completionSyllableCount = 0;
    int completionLetterCount = 0;
    QString readingGroup;
    RankingBreakdown breakdown;
};

}  // namespace private_ime

