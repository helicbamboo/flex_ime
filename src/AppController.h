#pragma once

#include "core/CandidateRepository.h"
#include "core/ContinuationStore.h"
#include "core/CustomLanguageStore.h"
#include "core/InputModes.h"
#include "core/InputRuleStore.h"
#include "core/InputRouteStore.h"
#include "core/PunctuationRuleStore.h"
#include "core/RankingEngine.h"
#include "core/UserPhraseStore.h"
#include "core/UserPreferenceStore.h"
#include "platform/FocusCapture.h"
#include "platform/KeyboardCapture.h"
#include "platform/MouseCapture.h"
#include "ui/CandidateWindow.h"
#include "ui/InputToolbarWindow.h"
#include "ui/SettingsWindow.h"
#include "ui/TrayController.h"

#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVector>

#include <cstdint>
#include <optional>
#include <unordered_map>

namespace private_ime {

class AppController : public QObject {
    Q_OBJECT

public:
    explicit AppController(QObject* parent = nullptr);
    ~AppController() override;

    bool initialize(bool openSettingsOnStart, bool startActive);
    void setActive(bool active);
    void showSettings();

private:
    enum class LearningDataKind {
        Preferences,
        UserPhrases,
        InputRoutes,
        Continuations,
    };

    struct QuoteState {
        bool nextSingleQuoteIsOpening = true;
        bool nextDoubleQuoteIsOpening = true;
    };

    bool handleKey(const KeyStroke& stroke);
    void resetShiftTap();
    QString takeChineseQuote(const PunctuationConversionRule& rule);
    void cycleLanguageMode();
    void setCustomLanguage(const QString& groupId);
    void setLanguageState(const InputLanguageState& languageState);
    bool handleCustomLanguageKey(const KeyStroke& stroke);
    void clearCustomLanguageBuffer();
    void setPunctuationMode(PunctuationMode punctuationMode);
    bool effectiveChinesePunctuation() const;
    void refreshMatches();
    void refreshSuffixSuggestions(const QString& baseText,
                                  std::uintptr_t targetWindow,
                                  bool refreshImmediately = false);
    void clearSuffixSuggestions(bool hideCandidate = true);
    void removeContinuationSuggestions();
    void scheduleUiRefresh();
    void refreshCandidateWindow();
    void commitCurrentCandidate(const QString& completionSuffix = {});
    void finishStagedComposition(const QString& completionSuffix = {});
    bool commitSuffixSuggestion(int index);
    bool undoLastStagedSelection();
    bool restoreStagedSelectionsToRaw();
    void recordCompletedSession(const QString& text,
                                const QString& pinyin,
                                qint64 completedAtMs,
                                qint64 selectionSequence,
                                bool countSelection);
    void recordConfirmedWord(const QString& text,
                             std::uintptr_t targetWindow,
                             qint64 confirmedAtMs,
                             qint64 selectionSequence);
    void scheduleLearningDataSave(LearningDataKind kind);
    void saveScheduledLearningData();
    void breakContinuationChain();
    void clearComposition();
    void applyExternalState();
    void reloadDictionary();
    void saveDictionary();
    void saveUserPhrases();
    void saveInputRules();
    void saveCustomLanguages();
    void savePunctuationRules();
    void saveUsageStats();
    void saveContinuations();
    void openDataDirectory();
    void shutdown();
    QString dataDirectory() const;

    CandidateRepository repository_;
    UserPreferenceStore preferences_;
    UserPhraseStore userPhrases_;
    ContinuationStore continuations_;
    CustomLanguageStore customLanguages_;
    InputRuleStore inputRules_;
    InputRouteStore inputRoutes_;
    PunctuationRuleStore punctuationRules_;
    RankingEngine ranking_;
    FocusCapture focusCapture_;
    KeyboardCapture keyboardCapture_;
    MouseCapture mouseCapture_;
    CandidateWindow candidateWindow_;
    InputToolbarWindow inputToolbarWindow_;
    SettingsWindow settingsWindow_;
    TrayController trayController_;
    QTimer continuationChainTimer_;
    QTimer learningSaveTimer_;

    QVector<RankedCandidate> currentMatches_;
    QVector<SuffixSuggestion> suffixSuggestions_;
    QString rawInput_;
    QString suffixBaseText_;
    QString lastConfirmedWord_;
    QString sessionText_;
    QStringList sessionTextParts_;
    QStringList sessionPinyinParts_;
    QStringList sessionConsumedParts_;
    QString customLanguageBuffer_;
    QVector<CandidateKind> sessionCandidateKinds_;
    std::uintptr_t composeTargetWindow_ = 0;
    std::uintptr_t suffixTargetWindow_ = 0;
    std::uintptr_t lastConfirmedWordWindow_ = 0;
    std::optional<QPoint> lastCaretAnchor_;
    std::unordered_map<std::uintptr_t, QuoteState> quoteStates_;
    int compositionCursor_ = 0;
    int selectedIndex_ = 0;
    int suffixSelectedIndex_ = -1;
    int page_ = 0;
    int suffixPage_ = 0;
    qint64 lastConfirmedWordAtMs_ = 0;
    bool active_ = false;
    InputLanguageState languageState_;
    PunctuationMode punctuationMode_ = PunctuationMode::FollowLanguage;
    bool phraseCompletionEnabled_ = true;
    bool suffixSuggestionsEnabled_ = true;
    bool continuationSuggestionsEnabled_ = true;
    bool initialized_ = false;
    bool uiRefreshPending_ = false;
    bool suffixTransitionPending_ = false;
    bool preferencesSavePending_ = false;
    bool userPhrasesSavePending_ = false;
    bool inputRoutesSavePending_ = false;
    bool continuationsSavePending_ = false;
    bool shuttingDown_ = false;
    bool shiftTapPending_ = false;
    bool shiftTapCancelled_ = false;
    std::uint32_t shiftTapKey_ = 0;
    std::uintptr_t customLanguageTargetWindow_ = 0;
};

}  // namespace private_ime

