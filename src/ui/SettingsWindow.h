#pragma once

#include "core/CandidateRepository.h"
#include "core/InputModes.h"
#include "core/InputRuleStore.h"
#include "core/UserPhraseStore.h"
#include "core/UserPreferenceStore.h"

#include <QHash>
#include <QVector>
#include <QWidget>

class QLabel;
class QLineEdit;
class QPushButton;
class QCheckBox;
class QEvent;
class QShowEvent;
class QTableWidget;

namespace private_ime {

class ContinuationStore;
class InputRouteStore;

class SettingsWindow : public QWidget {
    Q_OBJECT

public:
    explicit SettingsWindow(QWidget* parent = nullptr);

    void setDataSources(CandidateRepository* repository,
                        UserPreferenceStore* preferences,
                        UserPhraseStore* userPhrases,
                        InputRuleStore* inputRules,
                        InputRouteStore* inputRoutes,
                        ContinuationStore* continuations);
    void setActive(bool active);
    void setInputMode(bool chineseMode);
    void setPunctuationMode(PunctuationMode punctuationMode);
    void setPhraseCompletionEnabled(bool enabled);
    void setSuffixSuggestionsEnabled(bool enabled);
    void setContinuationSuggestionsEnabled(bool enabled);
    void refreshTable();
    void refreshCandidateStats(const QString& text,
                               const QString& pinyin);
    void refreshPhrases();
    void refreshContinuations();

signals:
    void activeToggleRequested(bool active);
    void dictionaryEdited();
    void phrasesEdited();
    void rulesEdited();
    void continuationsEdited();
    void usageStatsEdited();
    void phraseCompletionEnabledChanged(bool enabled);
    void suffixSuggestionsEnabledChanged(bool enabled);
    void continuationSuggestionsEnabledChanged(bool enabled);
    void reloadRequested();
    void openDataRequested();
    void quitRequested();

protected:
    void changeEvent(QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void buildUi();
    bool shouldRefreshTablesImmediately() const;
    void refreshStateLabel();
    void refreshSummary();
    void applyCandidateFilter();
    bool candidateMatchesSearch(int candidateIndex,
                                const QString& query) const;
    int candidateTableRow(int candidateIndex) const;
    void selectCandidateIndex(int candidateIndex);
    void addCandidate();
    void editSelectedCandidate();
    void deleteSelectedCandidate();
    void changeSelectedPriority(int delta);
    void adjustSelectedCandidateUsage();
    void deleteSelectedPhrase();
    void changeSelectedPhrasePriority(int delta);
    void adjustSelectedPhraseUsage();
    void deleteSelectedContinuation();
    void clearContinuations();
    void addInputRule();
    void editSelectedInputRule();
    void deleteSelectedInputRule();
    void toggleSelectedInputRule();
    void moveSelectedInputRule(int offset);
    int selectedRow() const;
    int selectedPhraseRow() const;
    int selectedContinuationRow() const;
    int selectedRuleRow() const;

    CandidateRepository* repository_ = nullptr;
    UserPreferenceStore* preferences_ = nullptr;
    UserPhraseStore* userPhrases_ = nullptr;
    InputRuleStore* inputRules_ = nullptr;
    InputRouteStore* inputRoutes_ = nullptr;
    ContinuationStore* continuations_ = nullptr;
    QPushButton* toggleButton_ = nullptr;
    QCheckBox* phraseCompletionCheckBox_ = nullptr;
    QCheckBox* suffixSuggestionsCheckBox_ = nullptr;
    QCheckBox* continuationSuggestionsCheckBox_ = nullptr;
    QLabel* stateLabel_ = nullptr;
    QLabel* summaryLabel_ = nullptr;
    QLineEdit* candidateSearchEdit_ = nullptr;
    QLabel* candidateSearchCountLabel_ = nullptr;
    QTableWidget* table_ = nullptr;
    QTableWidget* phraseTable_ = nullptr;
    QTableWidget* continuationTable_ = nullptr;
    QTableWidget* ruleTable_ = nullptr;
    bool active_ = false;
    bool chineseMode_ = true;
    PunctuationMode punctuationMode_ = PunctuationMode::FollowLanguage;
    bool suppressToggleSignal_ = false;
    bool tableRefreshPending_ = false;
    QHash<QString, QVector<int>> candidateRowsByText_;
    QVector<int> candidateIndicesByRow_;
    QHash<int, int> candidateRowsByIndex_;
};

}  // namespace private_ime

