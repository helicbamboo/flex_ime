#pragma once

#include "core/CandidateRepository.h"
#include "core/CustomLanguageStore.h"
#include "core/InputModes.h"
#include "core/InputRuleStore.h"
#include "core/PunctuationRuleStore.h"
#include "core/UserPhraseStore.h"
#include "core/UserPreferenceStore.h"

#include <QHash>
#include <QVector>
#include <QWidget>

class QLabel;
class QLineEdit;
class QPushButton;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QEvent;
class QResizeEvent;
class QShowEvent;
class QTableWidget;
class QTableWidgetItem;
class QTimer;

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
                        ContinuationStore* continuations,
                        CustomLanguageStore* customLanguages,
                        PunctuationRuleStore* punctuationRules);
    void setActive(bool active);
    void setLanguageState(const InputLanguageState& languageState);
    void setPunctuationMode(PunctuationMode punctuationMode);
    void setPhraseCompletionEnabled(bool enabled);
    void setSuffixSuggestionsEnabled(bool enabled);
    void setContinuationSuggestionsEnabled(bool enabled);
    void setTrailingInputPenaltyPerCharacter(double value);
    void refreshTable();
    void refreshCandidateStats(const QString& text,
                               const QString& pinyin);
    void refreshPhrases();
    void refreshContinuations();
    void refreshPunctuationRules();

signals:
    void activeToggleRequested(bool active);
    void dictionaryEdited();
    void phrasesEdited();
    void rulesEdited();
    void customLanguagesChanged();
    void punctuationRulesEdited();
    void customLanguageActivated(const QString& groupId);
    void continuationsEdited();
    void usageStatsEdited();
    void phraseCompletionEnabledChanged(bool enabled);
    void suffixSuggestionsEnabledChanged(bool enabled);
    void continuationSuggestionsEnabledChanged(bool enabled);
    void trailingInputPenaltyPerCharacterChanged(double value);
    void reloadRequested();
    void openDataRequested();
    void quitRequested();

protected:
    void changeEvent(QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void buildUi();
    void refreshDisplayMetrics();
    bool shouldRefreshTablesImmediately() const;
    void refreshStateLabel();
    void refreshSummary();
    void applyCandidateFilter();
    void applyPhraseFilter();
    bool candidateMatchesSearch(int candidateIndex,
                                const QString& query) const;
    bool phraseMatchesSearch(int phraseIndex,
                             const QString& query) const;
    int candidateTableRow(int candidateIndex) const;
    int phraseTableRow(int phraseIndex) const;
    void selectCandidateIndex(int candidateIndex);
    void selectPhraseIndex(int phraseIndex);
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
    void refreshCustomLanguages();
    void refreshCustomLanguageState();
    void refreshCustomLanguageRules();
    void addCustomLanguageGroup();
    void renameCustomLanguageGroup();
    void deleteCustomLanguageGroup();
    void toggleCustomLanguageCycle();
    void activateSelectedCustomLanguage();
    void addCustomLanguageRule();
    void customLanguageRuleItemChanged(QTableWidgetItem* item);
    void editSelectedCustomLanguageRule();
    void deleteSelectedCustomLanguageRule();
    void toggleSelectedCustomLanguageRule();
    void moveSelectedCustomLanguageRule(int offset);
    void applyPunctuationRuleTable();
    void schedulePunctuationRuleSave();
    void resetPunctuationRules();
    int selectedRow() const;
    int selectedPhraseIndex() const;
    int selectedContinuationRow() const;
    int selectedRuleRow() const;
    int selectedCustomLanguageGroupIndex() const;
    int selectedCustomLanguageRuleRow() const;

    CandidateRepository* repository_ = nullptr;
    UserPreferenceStore* preferences_ = nullptr;
    UserPhraseStore* userPhrases_ = nullptr;
    InputRuleStore* inputRules_ = nullptr;
    InputRouteStore* inputRoutes_ = nullptr;
    ContinuationStore* continuations_ = nullptr;
    CustomLanguageStore* customLanguages_ = nullptr;
    PunctuationRuleStore* punctuationRules_ = nullptr;
    QPushButton* toggleButton_ = nullptr;
    QCheckBox* phraseCompletionCheckBox_ = nullptr;
    QCheckBox* suffixSuggestionsCheckBox_ = nullptr;
    QCheckBox* continuationSuggestionsCheckBox_ = nullptr;
    QDoubleSpinBox* trailingInputPenaltySpinBox_ = nullptr;
    QCheckBox* customLanguageCycleCheckBox_ = nullptr;
    QLabel* stateLabel_ = nullptr;
    QLabel* candidateStatsLabel_ = nullptr;
    QLabel* phraseStatsLabel_ = nullptr;
    QLabel* continuationStatsLabel_ = nullptr;
    QLabel* customLanguageStatsLabel_ = nullptr;
    QLabel* ruleStatsLabel_ = nullptr;
    QLabel* punctuationStatsLabel_ = nullptr;
    QLineEdit* candidateSearchEdit_ = nullptr;
    QLabel* candidateSearchCountLabel_ = nullptr;
    QLineEdit* phraseSearchEdit_ = nullptr;
    QLabel* phraseSearchCountLabel_ = nullptr;
    QTableWidget* table_ = nullptr;
    QTableWidget* phraseTable_ = nullptr;
    QTableWidget* continuationTable_ = nullptr;
    QTableWidget* ruleTable_ = nullptr;
    QComboBox* customLanguageGroupCombo_ = nullptr;
    QTableWidget* customLanguageRuleTable_ = nullptr;
    QTableWidget* punctuationRuleTable_ = nullptr;
    QLabel* customLanguageHintLabel_ = nullptr;
    QTimer* punctuationSaveTimer_ = nullptr;
    bool active_ = false;
    InputLanguageState languageState_;
    PunctuationMode punctuationMode_ = PunctuationMode::FollowLanguage;
    bool suppressToggleSignal_ = false;
    bool suppressCustomLanguageSignals_ = false;
    bool refreshingPunctuationRules_ = false;
    bool tableRefreshPending_ = false;
    bool refreshingDisplay_ = false;
    QSize stableWindowSize_;
    qreal stableDevicePixelRatio_ = 0.0;
    QHash<QString, QVector<int>> candidateRowsByText_;
    QVector<int> candidateIndicesByRow_;
    QHash<int, int> candidateRowsByIndex_;
    QVector<int> phraseIndicesByRow_;
    QHash<int, int> phraseRowsByIndex_;
};

}  // namespace private_ime

