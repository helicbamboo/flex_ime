#pragma once

#include "core/CandidateRepository.h"
#include "core/InputModes.h"
#include "core/InputRuleStore.h"
#include "core/UserPhraseStore.h"
#include "core/UserPreferenceStore.h"

#include <QHash>
#include <QWidget>

class QLabel;
class QPushButton;
class QShowEvent;
class QTableWidget;

namespace private_ime {

class SettingsWindow : public QWidget {
    Q_OBJECT

public:
    explicit SettingsWindow(QWidget* parent = nullptr);

    void setDataSources(CandidateRepository* repository,
                        UserPreferenceStore* preferences,
                        UserPhraseStore* userPhrases,
                        InputRuleStore* inputRules);
    void setActive(bool active);
    void setInputMode(bool chineseMode);
    void setPunctuationMode(PunctuationMode punctuationMode);
    void refreshTable();
    void refreshCandidateStats(const QString& text);
    void refreshPhrases();

signals:
    void activeToggleRequested(bool active);
    void dictionaryEdited();
    void phrasesEdited();
    void rulesEdited();
    void reloadRequested();
    void openDataRequested();
    void quitRequested();

protected:
    void closeEvent(QCloseEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void buildUi();
    void refreshStateLabel();
    void refreshSummary();
    void addCandidate();
    void editSelectedCandidate();
    void deleteSelectedCandidate();
    void changeSelectedPriority(int delta);
    void deleteSelectedPhrase();
    void changeSelectedPhrasePriority(int delta);
    void addInputRule();
    void editSelectedInputRule();
    void deleteSelectedInputRule();
    void toggleSelectedInputRule();
    void moveSelectedInputRule(int offset);
    int selectedRow() const;
    int selectedPhraseRow() const;
    int selectedRuleRow() const;

    CandidateRepository* repository_ = nullptr;
    UserPreferenceStore* preferences_ = nullptr;
    UserPhraseStore* userPhrases_ = nullptr;
    InputRuleStore* inputRules_ = nullptr;
    QPushButton* toggleButton_ = nullptr;
    QLabel* stateLabel_ = nullptr;
    QLabel* summaryLabel_ = nullptr;
    QTableWidget* table_ = nullptr;
    QTableWidget* phraseTable_ = nullptr;
    QTableWidget* ruleTable_ = nullptr;
    bool active_ = false;
    bool chineseMode_ = true;
    PunctuationMode punctuationMode_ = PunctuationMode::FollowLanguage;
    bool suppressToggleSignal_ = false;
    bool tableRefreshPending_ = false;
    QHash<QString, QVector<int>> candidateRowsByText_;
};

}  // namespace private_ime

