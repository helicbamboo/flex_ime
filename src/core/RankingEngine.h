#pragma once

#include "core/CandidateRepository.h"
#include "core/ContinuationStore.h"
#include "core/InputRuleStore.h"
#include "core/InputRouteStore.h"
#include "core/Models.h"
#include "core/UserPhraseStore.h"
#include "core/UserPreferenceStore.h"

#include <QVector>

namespace private_ime {

class RankingEngine {
public:
    RankingEngine(CandidateRepository& repository, UserPreferenceStore& preferences);

    void setTrailingInputPenaltyPerCharacter(double value);
    QVector<RankedCandidate> rank(const QString& rawInput, qint64 nowMs) const;
    QVector<RankedCandidate> rankComposition(const QString& rawInput,
                                             const UserPhraseStore& phrases,
                                             const InputRuleStore& rules,
                                             const InputRouteStore& routes,
                                             qint64 nowMs,
                                             bool allowPhraseCompletion) const;
    QVector<SuffixSuggestion> rankSuffixSuggestions(
        const QString& baseText, const UserPhraseStore& phrases,
        qint64 currentSelectionSequence) const;
    QVector<SuffixSuggestion> rankContinuationSuggestions(
        const QString& fromText, const ContinuationStore& continuations,
        qint64 currentSelectionSequence) const;
    static QVector<int> syllableBoundaryOffsets(const QString& pinyin,
                                                const QString& rawInput,
                                                int consumedRawLength,
                                                const InputRuleStore& rules);
    double scoreCandidate(const CandidateDefinition& candidate,
                          const QString& rawInput,
                          qint64 nowMs) const;

private:
    static double matchScore(const CandidateDefinition& candidate, const QString& rawInput);
    static QString normalize(const QString& value);

    CandidateRepository& repository_;
    UserPreferenceStore& preferences_;
    double trailingInputPenaltyPerCharacter_ = 50.0;
};

}  // namespace private_ime

