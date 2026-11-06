#pragma once

#include "core/CandidateRepository.h"
#include "core/InputModes.h"
#include "core/InputRuleStore.h"
#include "core/InputRouteStore.h"
#include "core/RankingEngine.h"
#include "core/UserPhraseStore.h"
#include "core/UserPreferenceStore.h"
#include "platform/KeyboardCapture.h"
#include "ui/CandidateWindow.h"
#include "ui/InputToolbarWindow.h"
#include "ui/SettingsWindow.h"
#include "ui/TrayController.h"

#include <QObject>
#include <QStringList>
#include <QVector>

#include <cstdint>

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
    bool handleKey(const KeyStroke& stroke);
    void resetShiftTap();
    void setChineseMode(bool chineseMode);
    void setPunctuationMode(PunctuationMode punctuationMode);
    bool effectiveChinesePunctuation() const;
    void refreshMatches();
    void scheduleUiRefresh();
    void refreshCandidateWindow();
    void commitCurrentCandidate(const QString& completionSuffix = {});
    bool undoLastStagedSelection();
    void recordCompletedSession(const QString& text,
                                const QString& pinyin,
                                qint64 completedAtMs,
                                bool countSelection);
    void clearComposition();
    void applyExternalState();
    void reloadDictionary();
    void saveDictionary();
    void saveUserPhrases();
    void saveInputRules();
    void openDataDirectory();
    void shutdown();
    QString dataDirectory() const;

    CandidateRepository repository_;
    UserPreferenceStore preferences_;
    UserPhraseStore userPhrases_;
    InputRuleStore inputRules_;
    InputRouteStore inputRoutes_;
    RankingEngine ranking_;
    KeyboardCapture keyboardCapture_;
    CandidateWindow candidateWindow_;
    InputToolbarWindow inputToolbarWindow_;
    SettingsWindow settingsWindow_;
    TrayController trayController_;

    QVector<RankedCandidate> currentMatches_;
    QString rawInput_;
    QString sessionText_;
    QStringList sessionTextParts_;
    QStringList sessionPinyinParts_;
    QStringList sessionConsumedParts_;
    QVector<CandidateKind> sessionCandidateKinds_;
    std::uintptr_t composeTargetWindow_ = 0;
    int compositionCursor_ = 0;
    int selectedIndex_ = 0;
    int page_ = 0;
    bool active_ = false;
    bool chineseMode_ = true;
    PunctuationMode punctuationMode_ = PunctuationMode::FollowLanguage;
    bool initialized_ = false;
    bool uiRefreshPending_ = false;
    bool shuttingDown_ = false;
    bool shiftTapPending_ = false;
    bool shiftTapCancelled_ = false;
    std::uint32_t shiftTapKey_ = 0;
};

}  // namespace private_ime

