#include "ui/SettingsWindow.h"

#include "core/ContinuationStore.h"
#include "core/InputRouteStore.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEvent>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QShowEvent>
#include <QSpinBox>
#include <QStyle>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace private_ime {

namespace {

QString standardLevelLabel(int level) {
    switch (level) {
    case 1:
        return QStringLiteral("一级规范字");
    case 2:
        return QStringLiteral("二级规范字");
    case 3:
        return QStringLiteral("三级规范字");
    default:
        return QStringLiteral("扩展 / 异体");
    }
}

QColor standardLevelColor(int level) {
    switch (level) {
    case 1:
        return QColor(26, 107, 88);
    case 2:
        return QColor(67, 94, 132);
    case 3:
        return QColor(132, 91, 49);
    default:
        return QColor(116, 111, 105);
    }
}

QString normalizedSearchText(const QString& value) {
    QString normalized;
    normalized.reserve(value.size());
    for (const QChar character : value) {
        if (character.isLetterOrNumber()) {
            normalized.append(character.toLower());
        }
    }
    return normalized;
}

class CandidateEditorDialog : public QDialog {
public:
    explicit CandidateEditorDialog(QWidget* parent, const CandidateDefinition& initial)
        : QDialog(parent) {
        setWindowTitle(initial.text.isEmpty() ? QStringLiteral("新增候选词条")
                                              : QStringLiteral("编辑候选词条"));
        setMinimumWidth(430);

        textEdit_ = new QLineEdit(initial.text, this);
        pinyinEdit_ = new QLineEdit(initial.pinyin, this);
        prioritySpin_ = new QSpinBox(this);
        prioritySpin_->setRange(0, 1000);
        prioritySpin_->setValue(initial.basePriority);
        standardLevelCombo_ = new QComboBox(this);
        standardLevelCombo_->addItem(standardLevelLabel(1), 1);
        standardLevelCombo_->addItem(standardLevelLabel(2), 2);
        standardLevelCombo_->addItem(standardLevelLabel(3), 3);
        standardLevelCombo_->addItem(standardLevelLabel(0), 0);
        const int levelIndex =
            standardLevelCombo_->findData(std::clamp(initial.standardLevel, 0, 3));
        standardLevelCombo_->setCurrentIndex(std::max(0, levelIndex));

        auto* form = new QFormLayout;
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->addRow(QStringLiteral("词条"), textEdit_);
        form->addRow(QStringLiteral("完整拼音"), pinyinEdit_);
        form->addRow(QStringLiteral("来源分类"), standardLevelCombo_);
        form->addRow(QStringLiteral("基础优先级"), prioritySpin_);

        auto* hint = new QLabel(
            QStringLiteral("每个词条只对应一个完整拼音，不支持简拼或别名。"
                           "多音字请拆成多条；输入 ü 时写作 v。"
                           "来源分类只作标记，不会覆盖基础优先级。"),
            this);
        hint->setWordWrap(true);
        hint->setObjectName(QStringLiteral("hintLabel"));

        auto* buttons = new QDialogButtonBox(
            QDialogButtonBox::Cancel | QDialogButtonBox::Save, this);
        buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("保存"));
        buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(22, 20, 22, 18);
        layout->setSpacing(14);
        layout->addLayout(form);
        layout->addWidget(hint);
        layout->addWidget(buttons);
    }

    CandidateDefinition candidate() const {
        CandidateDefinition result;
        result.text = textEdit_->text().trimmed();
        result.pinyin = pinyinEdit_->text().trimmed().toLower();
        result.basePriority = prioritySpin_->value();
        result.standardLevel = standardLevelCombo_->currentData().toInt();
        return result;
    }

    void accept() override {
        if (textEdit_->text().trimmed().isEmpty() ||
            pinyinEdit_->text().trimmed().isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("词条不完整"),
                                 QStringLiteral("词条和完整拼音不能为空。"));
            return;
        }
        QDialog::accept();
    }

private:
    QLineEdit* textEdit_ = nullptr;
    QLineEdit* pinyinEdit_ = nullptr;
    QComboBox* standardLevelCombo_ = nullptr;
    QSpinBox* prioritySpin_ = nullptr;
};

class InputRuleEditorDialog : public QDialog {
public:
    explicit InputRuleEditorDialog(QWidget* parent, const InputRule& initial)
        : QDialog(parent) {
        setWindowTitle(initial.from.isEmpty()
                           ? QStringLiteral("新增输入改写规则")
                           : QStringLiteral("编辑输入改写规则"));
        setMinimumWidth(450);

        fromEdit_ = new QLineEdit(initial.from, this);
        toEdit_ = new QLineEdit(initial.to, this);
        modeCombo_ = new QComboBox(this);
        modeCombo_->addItem(QStringLiteral("字面量"), false);
        modeCombo_->addItem(QStringLiteral("正则表达式"), true);
        modeCombo_->setCurrentIndex(
            std::max(0, modeCombo_->findData(initial.useRegex)));

        auto* form = new QFormLayout;
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->addRow(QStringLiteral("匹配方式"), modeCombo_);
        form->addRow(QStringLiteral("输入中的形式"), fromEdit_);
        form->addRow(QStringLiteral("视同匹配"), toEdit_);
        const auto updatePlaceholders = [this] {
            const bool regex = modeCombo_->currentData().toBool();
            fromEdit_->setPlaceholderText(
                regex ? QStringLiteral("例如 ^(.+)n$")
                      : QStringLiteral("例如 in"));
            toEdit_->setPlaceholderText(
                regex ? QStringLiteral("例如 $1ng")
                      : QStringLiteral("例如 ing"));
        };
        updatePlaceholders();
        connect(modeCombo_, &QComboBox::currentIndexChanged, this,
                [updatePlaceholders](int) { updatePlaceholders(); });

        auto* hint = new QLabel(
            QStringLiteral(
                "这是单向匹配：左侧形式只在当前一个原始音节片段内视同右侧形式，"
                "原形式仍会保留匹配，同时增加右侧形式的匹配。规则不会改写词库"
                "拼音，也不会跨过音节边界。规则按列表顺序执行一轮；正则模式中"
                "左侧是表达式，右侧是替换文本，捕获组可用 $1、$2 或 \\1、\\2 引用。"),
            this);
        hint->setWordWrap(true);
        hint->setObjectName(QStringLiteral("hintLabel"));

        auto* buttons = new QDialogButtonBox(
            QDialogButtonBox::Cancel | QDialogButtonBox::Save, this);
        buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("保存"));
        buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(22, 20, 22, 18);
        layout->setSpacing(14);
        layout->addLayout(form);
        layout->addWidget(hint);
        layout->addWidget(buttons);
    }

    InputRule rule() const {
        InputRule result;
        result.useRegex = modeCombo_->currentData().toBool();
        result.from =
            result.useRegex ? fromEdit_->text().trimmed()
                            : InputRuleStore::normalizeForm(fromEdit_->text());
        result.to =
            result.useRegex ? toEdit_->text().trimmed()
                            : InputRuleStore::normalizeForm(toEdit_->text());
        result.enabled = true;
        return result;
    }

    void accept() override {
        const auto inputRule = rule();
        QString validationError;
        if (!InputRuleStore::isValidRule(inputRule, &validationError)) {
            QMessageBox::warning(
                this, QStringLiteral("规则无效"),
                validationError.isEmpty()
                    ? QStringLiteral("请检查规则内容。")
                    : validationError);
            return;
        }
        if (!inputRule.useRegex &&
            inputRule.from == inputRule.to) {
            QMessageBox::warning(
                this, QStringLiteral("规则没有变化"),
                QStringLiteral("“输入中的形式”和“视同匹配”不能相同。"));
            return;
        }
        QDialog::accept();
    }

private:
    QComboBox* modeCombo_ = nullptr;
    QLineEdit* fromEdit_ = nullptr;
    QLineEdit* toEdit_ = nullptr;
};

class UsageAdjustmentDialog : public QDialog {
public:
    struct RouteEntry {
        QString key;
        QString rawInput;
        int selectionCount = 0;
        int selectionCountOffset = 0;
    };

    UsageAdjustmentDialog(QWidget* parent, const QString& text,
                          const QString& pinyin, int globalSelectionCount,
                          int globalSelectionCountOffset,
                          const QVector<RouteEntry>& routes)
        : QDialog(parent) {
        setWindowTitle(QStringLiteral("调整使用次数 · %1").arg(text));
        resize(720, 430);
        setMinimumSize(620, 360);

        auto* identity = new QLabel(
            QStringLiteral("%1  ·  %2").arg(text, pinyin), this);
        identity->setObjectName(QStringLiteral("summary"));

        auto* hint = new QLabel(
            QStringLiteral(
                "偏移量会直接加到原始使用次数上，得到有效次数后再进入原有的"
                "长短期排序公式；有效次数最低按 0 计算。总次数偏移作用于"
                "当前读音的全部输入路径，不会合并该字其他读音；路径偏移只"
                "作用于下方对应的完整输入路径。"),
            this);
        hint->setWordWrap(true);
        hint->setObjectName(QStringLiteral("hintLabel"));

        globalSpin_ = new QSpinBox(this);
        globalSpin_->setRange(-kSelectionCountOffsetLimit,
                              kSelectionCountOffsetLimit);
        globalSpin_->setValue(globalSelectionCountOffset);
        globalSpin_->setAlignment(Qt::AlignCenter);
        globalEffective_ = new QLabel(this);
        globalEffective_->setMinimumWidth(150);
        updateGlobalEffective(globalSelectionCount);
        connect(globalSpin_, qOverload<int>(&QSpinBox::valueChanged), this,
                [this, globalSelectionCount](int value) {
                    const int effective =
                        effectiveSelectionCount(globalSelectionCount, value);
                    globalEffective_->setText(
                        QStringLiteral("有效次数：%1").arg(effective));
                });

        auto* globalEditor = new QWidget(this);
        auto* globalLayout = new QHBoxLayout(globalEditor);
        globalLayout->setContentsMargins(0, 0, 0, 0);
        globalLayout->setSpacing(12);
        globalLayout->addWidget(globalSpin_);
        globalLayout->addWidget(globalEffective_);
        globalLayout->addStretch(1);

        auto* form = new QFormLayout;
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->addRow(
            QStringLiteral("全部使用次数偏移（原始 %1）")
                .arg(globalSelectionCount),
            globalEditor);

        routeTable_ = new QTableWidget(this);
        routeTable_->setColumnCount(4);
        routeTable_->setHorizontalHeaderLabels(
            {QStringLiteral("输入路径"), QStringLiteral("原始次数"),
             QStringLiteral("手动偏移"), QStringLiteral("有效次数")});
        routeTable_->horizontalHeader()->setSectionResizeMode(
            0, QHeaderView::Stretch);
        for (int column = 1; column < 4; ++column) {
            routeTable_->horizontalHeader()->setSectionResizeMode(
                column, QHeaderView::ResizeToContents);
        }
        routeTable_->verticalHeader()->setVisible(false);
        routeTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
        routeTable_->setSelectionMode(QAbstractItemView::SingleSelection);
        routeTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        routeTable_->setAlternatingRowColors(true);
        routeTable_->setShowGrid(false);
        routeTable_->verticalHeader()->setDefaultSectionSize(36);
        routeTable_->setRowCount(routes.size());
        for (int row = 0; row < routes.size(); ++row) {
            const auto& route = routes.at(row);
            routeKeys_.append(route.key);
            auto* pathItem = new QTableWidgetItem(route.rawInput);
            auto* countItem =
                new QTableWidgetItem(QString::number(route.selectionCount));
            auto* effectiveItem = new QTableWidgetItem;
            pathItem->setForeground(QColor(55, 72, 63));
            countItem->setTextAlignment(Qt::AlignCenter);
            effectiveItem->setTextAlignment(Qt::AlignCenter);

            auto* offsetSpin = new QSpinBox(routeTable_);
            offsetSpin->setRange(-kSelectionCountOffsetLimit,
                                 kSelectionCountOffsetLimit);
            offsetSpin->setValue(route.selectionCountOffset);
            offsetSpin->setAlignment(Qt::AlignCenter);
            offsetSpins_.append(offsetSpin);
            const int effective = effectiveSelectionCount(
                route.selectionCount, route.selectionCountOffset);
            effectiveItem->setText(QString::number(effective));
            connect(offsetSpin, qOverload<int>(&QSpinBox::valueChanged),
                    this,
                    [effectiveItem,
                     selectionCount = route.selectionCount](int value) {
                        effectiveItem->setText(QString::number(
                            effectiveSelectionCount(selectionCount, value)));
                    });

            routeTable_->setItem(row, 0, pathItem);
            routeTable_->setItem(row, 1, countItem);
            routeTable_->setCellWidget(row, 2, offsetSpin);
            routeTable_->setItem(row, 3, effectiveItem);
        }

        auto* routesHint = new QLabel(
            routes.isEmpty()
                ? QStringLiteral("这个读音还没有记录到具体的完整输入路径。")
                : QStringLiteral(
                      "路径按实际输入字符串分别记录。例如 zai'j 与 zaij "
                      "是两条不同的路径。"),
            this);
        routesHint->setObjectName(QStringLiteral("hintLabel"));
        routesHint->setWordWrap(true);

        auto* buttons = new QDialogButtonBox(
            QDialogButtonBox::Cancel | QDialogButtonBox::Save, this);
        buttons->button(QDialogButtonBox::Save)->setText(QStringLiteral("应用"));
        buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(22, 20, 22, 18);
        layout->setSpacing(14);
        layout->addWidget(identity);
        layout->addWidget(hint);
        layout->addLayout(form);
        layout->addWidget(routesHint);
        layout->addWidget(routeTable_, 1);
        layout->addWidget(buttons);
    }

    int globalSelectionCountOffset() const {
        return globalSpin_->value();
    }

    QHash<QString, int> routeSelectionCountOffsets() const {
        QHash<QString, int> offsets;
        for (int row = 0; row < offsetSpins_.size(); ++row) {
            if (row >= routeKeys_.size()) {
                continue;
            }
            offsets.insert(routeKeys_.at(row),
                           offsetSpins_.at(row)->value());
        }
        return offsets;
    }

private:
    void updateGlobalEffective(int globalSelectionCount) {
        globalEffective_->setText(
            QStringLiteral("有效次数：%1")
                .arg(effectiveSelectionCount(
                    globalSelectionCount, globalSpin_->value())));
    }

    QSpinBox* globalSpin_ = nullptr;
    QLabel* globalEffective_ = nullptr;
    QTableWidget* routeTable_ = nullptr;
    QStringList routeKeys_;
    QVector<QSpinBox*> offsetSpins_;
};

}  // namespace

SettingsWindow::SettingsWindow(QWidget* parent) : QWidget(parent) {
    setWindowTitle(QStringLiteral("私序输入 · 设置"));
    resize(900, 650);
    setMinimumSize(760, 540);
    buildUi();
}

void SettingsWindow::setDataSources(CandidateRepository* repository,
                                    UserPreferenceStore* preferences,
                                    UserPhraseStore* userPhrases,
                                    InputRuleStore* inputRules,
                                    InputRouteStore* inputRoutes,
                                    ContinuationStore* continuations) {
    repository_ = repository;
    preferences_ = preferences;
    userPhrases_ = userPhrases;
    inputRules_ = inputRules;
    inputRoutes_ = inputRoutes;
    continuations_ = continuations;
    refreshTable();
}

void SettingsWindow::setActive(bool active) {
    active_ = active;
    suppressToggleSignal_ = true;
    toggleButton_->setChecked(active);
    suppressToggleSignal_ = false;
    toggleButton_->setText(active ? QStringLiteral("接管输入：开启")
                                  : QStringLiteral("接管输入：关闭"));
    toggleButton_->setProperty("active", active);
    toggleButton_->style()->unpolish(toggleButton_);
    toggleButton_->style()->polish(toggleButton_);
    stateLabel_->setProperty("active", active);
    stateLabel_->style()->unpolish(stateLabel_);
    stateLabel_->style()->polish(stateLabel_);
    refreshStateLabel();
}

void SettingsWindow::setInputMode(bool chineseMode) {
    chineseMode_ = chineseMode;
    refreshStateLabel();
}

void SettingsWindow::setPunctuationMode(PunctuationMode punctuationMode) {
    punctuationMode_ = punctuationMode;
    refreshStateLabel();
}

void SettingsWindow::setPhraseCompletionEnabled(bool enabled) {
    if (phraseCompletionCheckBox_ == nullptr ||
        phraseCompletionCheckBox_->isChecked() == enabled) {
        return;
    }
    const QSignalBlocker blocker(phraseCompletionCheckBox_);
    phraseCompletionCheckBox_->setChecked(enabled);
}

void SettingsWindow::setSuffixSuggestionsEnabled(bool enabled) {
    if (suffixSuggestionsCheckBox_ == nullptr ||
        suffixSuggestionsCheckBox_->isChecked() == enabled) {
        return;
    }
    const QSignalBlocker blocker(suffixSuggestionsCheckBox_);
    suffixSuggestionsCheckBox_->setChecked(enabled);
}

void SettingsWindow::setContinuationSuggestionsEnabled(bool enabled) {
    if (continuationSuggestionsCheckBox_ == nullptr ||
        continuationSuggestionsCheckBox_->isChecked() == enabled) {
        return;
    }
    const QSignalBlocker blocker(continuationSuggestionsCheckBox_);
    continuationSuggestionsCheckBox_->setChecked(enabled);
}

void SettingsWindow::refreshTable() {
    if (repository_ == nullptr || preferences_ == nullptr ||
        userPhrases_ == nullptr || inputRules_ == nullptr ||
        inputRoutes_ == nullptr || continuations_ == nullptr) {
        return;
    }
    if (!shouldRefreshTablesImmediately()) {
        tableRefreshPending_ = true;
        return;
    }
    tableRefreshPending_ = false;

    const int previousCandidateIndex = selectedRow();
    table_->setUpdatesEnabled(false);
    table_->setRowCount(0);
    const auto& candidates = repository_->candidates();
    const QString query =
        candidateSearchEdit_ != nullptr
            ? candidateSearchEdit_->text().trimmed()
            : QString();
    QVector<int> matchingCandidateIndices;
    matchingCandidateIndices.reserve(candidates.size());
    for (int index = 0; index < candidates.size(); ++index) {
        if (candidateMatchesSearch(index, query)) {
            matchingCandidateIndices.append(index);
        }
    }

    table_->setRowCount(matchingCandidateIndices.size());
    candidateRowsByText_.clear();
    candidateRowsByText_.reserve(matchingCandidateIndices.size());
    candidateIndicesByRow_ = matchingCandidateIndices;
    candidateRowsByIndex_.clear();
    candidateRowsByIndex_.reserve(matchingCandidateIndices.size());

    for (int row = 0; row < matchingCandidateIndices.size(); ++row) {
        const int candidateIndex = matchingCandidateIndices.at(row);
        const auto& candidate = candidates.at(candidateIndex);
        const auto& stats =
            preferences_->statsFor(candidate.text, candidate.pinyin);
        candidateRowsByText_[candidate.text].append(row);
        candidateRowsByIndex_.insert(candidateIndex, row);

        auto* textItem = new QTableWidgetItem(candidate.text);
        auto* pinyinItem = new QTableWidgetItem(candidate.pinyin);
        auto* levelItem = new QTableWidgetItem(standardLevelLabel(candidate.standardLevel));
        auto* priorityItem = new QTableWidgetItem(QString::number(candidate.basePriority));
        const int effectiveSelections = effectiveSelectionCount(
            stats.selectionCount, stats.selectionCountOffset);
        auto* selectionItem =
            new QTableWidgetItem(QString::number(effectiveSelections));
        selectionItem->setToolTip(
            QStringLiteral("原始次数：%1\n手动偏移：%2\n有效次数：%3")
                .arg(stats.selectionCount)
                .arg(stats.selectionCountOffset)
                .arg(effectiveSelections));
        const auto lastUsed =
            stats.lastSelectedMs > 0
                ? QDateTime::fromMSecsSinceEpoch(stats.lastSelectedMs)
                      .toString(QStringLiteral("MM-dd HH:mm"))
                : QStringLiteral("从未");
        auto* lastUsedItem = new QTableWidgetItem(lastUsed);

        levelItem->setTextAlignment(Qt::AlignCenter);
        priorityItem->setTextAlignment(Qt::AlignCenter);
        selectionItem->setTextAlignment(Qt::AlignCenter);
        lastUsedItem->setTextAlignment(Qt::AlignCenter);
        pinyinItem->setForeground(QColor(99, 112, 105));
        levelItem->setForeground(standardLevelColor(candidate.standardLevel));

        table_->setItem(row, 0, textItem);
        table_->setItem(row, 1, pinyinItem);
        table_->setItem(row, 2, levelItem);
        table_->setItem(row, 3, priorityItem);
        table_->setItem(row, 4, selectionItem);
        table_->setItem(row, 5, lastUsedItem);
    }
    table_->setUpdatesEnabled(true);
    if (candidateSearchCountLabel_ != nullptr) {
        candidateSearchCountLabel_->setText(
            query.isEmpty()
                ? QStringLiteral("共 %1 条").arg(matchingCandidateIndices.size())
                : QStringLiteral("显示 %1 / %2 条")
                      .arg(matchingCandidateIndices.size())
                      .arg(candidates.size()));
    }

    refreshPhrases();
    refreshContinuations();

    const int previousRuleRow = ruleTable_->currentRow();
    ruleTable_->setRowCount(0);
    const auto& rules = inputRules_->rules();
    ruleTable_->setRowCount(rules.size());
    for (int row = 0; row < rules.size(); ++row) {
        const auto& rule = rules.at(row);
        auto* statusItem = new QTableWidgetItem(
            rule.enabled ? QStringLiteral("启用") : QStringLiteral("停用"));
        auto* modeItem = new QTableWidgetItem(
            rule.useRegex ? QStringLiteral("正则表达式")
                          : QStringLiteral("字面量"));
        auto* fromItem = new QTableWidgetItem(rule.from);
        auto* toItem = new QTableWidgetItem(rule.to);

        statusItem->setTextAlignment(Qt::AlignCenter);
        modeItem->setTextAlignment(Qt::AlignCenter);
        statusItem->setForeground(
            rule.enabled ? QColor(26, 107, 88) : QColor(116, 111, 105));
        modeItem->setForeground(QColor(99, 112, 105));
        fromItem->setTextAlignment(Qt::AlignCenter);
        toItem->setTextAlignment(Qt::AlignCenter);

        ruleTable_->setItem(row, 0, statusItem);
        ruleTable_->setItem(row, 1, modeItem);
        ruleTable_->setItem(row, 2, fromItem);
        ruleTable_->setItem(row, 3, toItem);
    }

    refreshSummary();

    if (candidateTableRow(previousCandidateIndex) >= 0) {
        selectCandidateIndex(previousCandidateIndex);
    } else if (!matchingCandidateIndices.isEmpty()) {
        selectCandidateIndex(matchingCandidateIndices.first());
    } else {
        table_->clearSelection();
    }
    if (previousRuleRow >= 0 && previousRuleRow < ruleTable_->rowCount()) {
        ruleTable_->selectRow(previousRuleRow);
    }
}

void SettingsWindow::refreshCandidateStats(const QString& text,
                                           const QString& pinyin) {
    if (repository_ == nullptr || preferences_ == nullptr ||
        table_ == nullptr) {
        return;
    }
    if (!shouldRefreshTablesImmediately()) {
        tableRefreshPending_ = true;
        return;
    }

    const auto iterator = candidateRowsByText_.constFind(text);
    if (iterator == candidateRowsByText_.cend()) {
        return;
    }

    const auto& stats = preferences_->statsFor(text, pinyin);
    const int effectiveSelections = effectiveSelectionCount(
        stats.selectionCount, stats.selectionCountOffset);
    const auto lastUsed =
        stats.lastSelectedMs > 0
            ? QDateTime::fromMSecsSinceEpoch(stats.lastSelectedMs)
                  .toString(QStringLiteral("MM-dd HH:mm"))
            : QStringLiteral("从未");
    for (const int row : iterator.value()) {
        if (row < 0 || row >= table_->rowCount()) {
            continue;
        }
        const int candidateIndex = candidateIndicesByRow_.value(row, -1);
        if (candidateIndex < 0 ||
            candidateIndex >= repository_->candidates().size()) {
            continue;
        }
        const auto& candidate =
            repository_->candidates().at(candidateIndex);
        if (candidate.pinyin.compare(pinyin, Qt::CaseInsensitive) != 0) {
            continue;
        }
        auto* selectionItem = table_->item(row, 4);
        auto* lastUsedItem = table_->item(row, 5);
        if (selectionItem != nullptr) {
            selectionItem->setText(QString::number(effectiveSelections));
            selectionItem->setToolTip(
                QStringLiteral("原始次数：%1\n手动偏移：%2\n有效次数：%3")
                    .arg(stats.selectionCount)
                    .arg(stats.selectionCountOffset)
                    .arg(effectiveSelections));
        }
        if (lastUsedItem != nullptr) {
            lastUsedItem->setText(lastUsed);
        }
    }
}

void SettingsWindow::applyCandidateFilter() {
    refreshTable();
}

bool SettingsWindow::candidateMatchesSearch(
    int candidateIndex, const QString& query) const {
    if (repository_ == nullptr || candidateIndex < 0 ||
        candidateIndex >= repository_->candidates().size()) {
        return false;
    }
    if (query.isEmpty()) {
        return true;
    }

    const auto& candidate =
        repository_->candidates().at(candidateIndex);
    if (candidate.text.contains(query, Qt::CaseInsensitive) ||
        candidate.pinyin.contains(query, Qt::CaseInsensitive)) {
        return true;
    }

    const QString normalizedQuery = normalizedSearchText(query);
    return !normalizedQuery.isEmpty() &&
           repository_->normalizedPinyinAt(candidateIndex)
               .contains(normalizedQuery);
}

int SettingsWindow::candidateTableRow(int candidateIndex) const {
    return candidateRowsByIndex_.value(candidateIndex, -1);
}

void SettingsWindow::selectCandidateIndex(int candidateIndex) {
    const int row = candidateTableRow(candidateIndex);
    if (row < 0 || row >= table_->rowCount()) {
        return;
    }
    table_->selectRow(row);
    table_->scrollToItem(table_->item(row, 0));
}

void SettingsWindow::refreshPhrases() {
    if (userPhrases_ == nullptr || phraseTable_ == nullptr) {
        return;
    }
    if (!shouldRefreshTablesImmediately()) {
        tableRefreshPending_ = true;
        return;
    }

    const int previousRow = phraseTable_->currentRow();
    phraseTable_->setUpdatesEnabled(false);
    phraseTable_->setRowCount(0);
    const auto& phrases = userPhrases_->phrases();
    phraseTable_->setRowCount(phrases.size());
    for (int row = 0; row < phrases.size(); ++row) {
        const auto& phrase = phrases.at(row);
        auto* textItem = new QTableWidgetItem(phrase.text);
        auto* pinyinItem = new QTableWidgetItem(phrase.pinyin);
        auto* priorityItem =
            new QTableWidgetItem(QString::number(phrase.basePriority));
        const int effectiveSelections = effectiveSelectionCount(
            phrase.selectionCount, phrase.selectionCountOffset);
        auto* selectionItem =
            new QTableWidgetItem(QString::number(effectiveSelections));
        selectionItem->setToolTip(
            QStringLiteral("原始次数：%1\n手动偏移：%2\n有效次数：%3")
                .arg(phrase.selectionCount)
                .arg(phrase.selectionCountOffset)
                .arg(effectiveSelections));
        const auto lastUsed =
            phrase.lastSelectedMs > 0
                ? QDateTime::fromMSecsSinceEpoch(phrase.lastSelectedMs)
                      .toString(QStringLiteral("MM-dd HH:mm"))
                : QStringLiteral("从未");
        auto* lastUsedItem = new QTableWidgetItem(lastUsed);

        pinyinItem->setForeground(QColor(99, 112, 105));
        priorityItem->setTextAlignment(Qt::AlignCenter);
        selectionItem->setTextAlignment(Qt::AlignCenter);
        lastUsedItem->setTextAlignment(Qt::AlignCenter);

        phraseTable_->setItem(row, 0, textItem);
        phraseTable_->setItem(row, 1, pinyinItem);
        phraseTable_->setItem(row, 2, priorityItem);
        phraseTable_->setItem(row, 3, selectionItem);
        phraseTable_->setItem(row, 4, lastUsedItem);
    }
    phraseTable_->setUpdatesEnabled(true);

    if (previousRow >= 0 && previousRow < phraseTable_->rowCount()) {
        phraseTable_->selectRow(previousRow);
    }
    refreshSummary();
}

void SettingsWindow::refreshContinuations() {
    if (continuations_ == nullptr || continuationTable_ == nullptr) {
        return;
    }
    if (!shouldRefreshTablesImmediately()) {
        tableRefreshPending_ = true;
        return;
    }

    QString previousFrom;
    QString previousTo;
    const int previousRow = continuationTable_->currentRow();
    if (previousRow >= 0 && previousRow < continuationTable_->rowCount()) {
        const auto* fromItem =
            continuationTable_->item(previousRow, 0);
        const auto* toItem =
            continuationTable_->item(previousRow, 1);
        if (fromItem != nullptr && toItem != nullptr) {
            previousFrom = fromItem->text();
            previousTo = toItem->text();
        }
    }

    continuationTable_->setUpdatesEnabled(false);
    continuationTable_->setRowCount(0);
    const auto pairs = continuations_->allPairs();
    continuationTable_->setRowCount(pairs.size());
    int selectedRow = -1;
    for (int row = 0; row < pairs.size(); ++row) {
        const auto& pair = pairs.at(row);
        auto* fromItem = new QTableWidgetItem(pair.fromText);
        auto* toItem = new QTableWidgetItem(pair.toText);
        auto* selectionItem =
            new QTableWidgetItem(QString::number(pair.selectionCount));
        auto* recentUsageItem = new QTableWidgetItem(
            QString::number(pair.recentUsage, 'f', 3));
        const auto lastUsed =
            pair.lastSelectedMs > 0
                ? QDateTime::fromMSecsSinceEpoch(pair.lastSelectedMs)
                      .toString(QStringLiteral("MM-dd HH:mm"))
                : QStringLiteral("从未");
        auto* lastUsedItem = new QTableWidgetItem(lastUsed);

        selectionItem->setTextAlignment(Qt::AlignCenter);
        recentUsageItem->setTextAlignment(Qt::AlignCenter);
        lastUsedItem->setTextAlignment(Qt::AlignCenter);
        selectionItem->setForeground(
            pair.selectionCount > 0 ? QColor(26, 107, 88)
                                    : QColor(116, 111, 105));
        recentUsageItem->setForeground(QColor(99, 112, 105));

        continuationTable_->setItem(row, 0, fromItem);
        continuationTable_->setItem(row, 1, toItem);
        continuationTable_->setItem(row, 2, selectionItem);
        continuationTable_->setItem(row, 3, recentUsageItem);
        continuationTable_->setItem(row, 4, lastUsedItem);

        if (pair.fromText == previousFrom && pair.toText == previousTo) {
            selectedRow = row;
        }
    }
    continuationTable_->setUpdatesEnabled(true);

    if (selectedRow < 0 && continuationTable_->rowCount() > 0) {
        selectedRow = 0;
    }
    if (selectedRow >= 0) {
        continuationTable_->selectRow(selectedRow);
    } else {
        continuationTable_->clearSelection();
    }
    refreshSummary();
}

void SettingsWindow::refreshSummary() {
    if (repository_ == nullptr || userPhrases_ == nullptr ||
        inputRules_ == nullptr || continuations_ == nullptr ||
        summaryLabel_ == nullptr) {
        return;
    }

    const auto& candidates = repository_->candidates();
    const auto& phrases = userPhrases_->phrases();
    const auto& rules = inputRules_->rules();
    const auto standardCount = std::count_if(
        candidates.cbegin(), candidates.cend(),
        [](const auto& candidate) { return candidate.standardLevel > 0; });
    const auto enabledRuleCount = std::count_if(
        rules.cbegin(), rules.cend(),
        [](const auto& rule) { return rule.enabled; });
    summaryLabel_->setText(
        QStringLiteral("单字词库 %1 条：规范字 %2 条，扩展 / 异体 %3 条；"
                       "用户词组 %4 条；输入改写规则 %5 条，启用 %6 条；"
                       "连锁续写 %7 对。")
            .arg(candidates.size())
            .arg(standardCount)
            .arg(candidates.size() - standardCount)
            .arg(phrases.size())
            .arg(rules.size())
            .arg(enabledRuleCount)
            .arg(continuations_->pairCount()));
}

void SettingsWindow::closeEvent(QCloseEvent* event) {
    hide();
    event->ignore();
}

void SettingsWindow::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() != QEvent::ActivationChange ||
        !tableRefreshPending_ || !isActiveWindow()) {
        return;
    }
    QTimer::singleShot(0, this, [this] {
        if (tableRefreshPending_ &&
            shouldRefreshTablesImmediately()) {
            refreshTable();
        }
    });
}

void SettingsWindow::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    if (tableRefreshPending_) {
        QTimer::singleShot(0, this, [this] {
            if (tableRefreshPending_ &&
                shouldRefreshTablesImmediately()) {
                refreshTable();
            }
        });
    }
}

bool SettingsWindow::shouldRefreshTablesImmediately() const {
    return isVisible() && !isMinimized() && isActiveWindow();
}

void SettingsWindow::buildUi() {
    auto* title = new QLabel(QStringLiteral("私序输入"), this);
    title->setObjectName(QStringLiteral("title"));
    auto* subtitle = new QLabel(
        QStringLiteral("一个由你掌控候选排序的 Windows 输入原型"), this);
    subtitle->setObjectName(QStringLiteral("subtitle"));

    auto* titleBlock = new QVBoxLayout;
    titleBlock->setSpacing(2);
    titleBlock->addWidget(title);
    titleBlock->addWidget(subtitle);

    toggleButton_ = new QPushButton(this);
    toggleButton_->setObjectName(QStringLiteral("toggleButton"));
    toggleButton_->setCheckable(true);
    toggleButton_->setMinimumWidth(160);
    connect(toggleButton_, &QPushButton::clicked, this, [this](bool checked) {
        if (!suppressToggleSignal_) {
            emit activeToggleRequested(checked);
        }
    });

    auto* header = new QHBoxLayout;
    header->addLayout(titleBlock, 1);
    header->addWidget(toggleButton_, 0, Qt::AlignVCenter);

    stateLabel_ = new QLabel(this);
    stateLabel_->setObjectName(QStringLiteral("stateLabel"));
    stateLabel_->setWordWrap(true);

    auto* shortcut = new QLabel(
        QStringLiteral("快捷键  Ctrl+Alt+Space 接管  ·  Shift 切换中英文  ·  字母输入  ·  左右移动/选词  ·  "
                       "数字或空格上屏  ·  Backspace/Delete 删除拼音  ·  Esc 清除  ·  PgUp/PgDn 翻页"),
        this);
    shortcut->setObjectName(QStringLiteral("shortcut"));
    shortcut->setWordWrap(true);

    summaryLabel_ = new QLabel(this);
    summaryLabel_->setObjectName(QStringLiteral("summary"));

    phraseCompletionCheckBox_ = new QCheckBox(
        QStringLiteral("用户词组向后补全"), this);
    phraseCompletionCheckBox_->setToolTip(
        QStringLiteral(
            "开启后，输入可匹配某个用户词组的前半段并补出剩余音节。"
            "补全候选最多排第二位；没有普通候选时不显示。"));
    connect(phraseCompletionCheckBox_, &QCheckBox::toggled, this,
            &SettingsWindow::phraseCompletionEnabledChanged);

    suffixSuggestionsCheckBox_ = new QCheckBox(
        QStringLiteral("已确认词组后缀建议"), this);
    suffixSuggestionsCheckBox_->setToolTip(
        QStringLiteral(
            "开启后，确认一个用户词组上屏时，会另外列出以它为前缀的"
            "已学词组后缀。选择后缀后才会记录该完整词组的使用。"));
    connect(suffixSuggestionsCheckBox_, &QCheckBox::toggled, this,
            &SettingsWindow::suffixSuggestionsEnabledChanged);

    continuationSuggestionsCheckBox_ = new QCheckBox(
        QStringLiteral("连锁续写建议"), this);
    continuationSuggestionsCheckBox_->setToolTip(
        QStringLiteral(
            "开启后，在同一窗口连续确认两个中文词时会记录它们的前后关系。"
            "确认一个词后，会列出以它为前词的续写候选；只有实际选择"
            "续写候选才增加该配对的使用次数。"));
    connect(continuationSuggestionsCheckBox_, &QCheckBox::toggled, this,
            &SettingsWindow::continuationSuggestionsEnabledChanged);

    auto* completionOptions = new QHBoxLayout;
    completionOptions->setSpacing(22);
    completionOptions->addWidget(phraseCompletionCheckBox_);
    completionOptions->addWidget(suffixSuggestionsCheckBox_);
    completionOptions->addWidget(continuationSuggestionsCheckBox_);
    completionOptions->addStretch(1);

    candidateSearchEdit_ = new QLineEdit(this);
    candidateSearchEdit_->setPlaceholderText(
        QStringLiteral("搜索汉字或拼音"));
    candidateSearchEdit_->setClearButtonEnabled(true);
    candidateSearchCountLabel_ = new QLabel(this);
    candidateSearchCountLabel_->setObjectName(
        QStringLiteral("candidateSearchCount"));
    connect(candidateSearchEdit_, &QLineEdit::textChanged, this,
            [this](const QString&) { applyCandidateFilter(); });

    table_ = new QTableWidget(this);
    table_->setColumnCount(6);
    table_->setHorizontalHeaderLabels(
        {QStringLiteral("词条"), QStringLiteral("完整拼音"),
         QStringLiteral("来源分类"), QStringLiteral("基础优先级"),
         QStringLiteral("有效次数"), QStringLiteral("最近使用")});
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);
    table_->verticalHeader()->setVisible(false);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setAlternatingRowColors(true);
    table_->setShowGrid(false);
    table_->verticalHeader()->setDefaultSectionSize(34);
    connect(table_, &QTableWidget::cellDoubleClicked, this,
            [this](int, int) { editSelectedCandidate(); });

    phraseTable_ = new QTableWidget(this);
    phraseTable_->setColumnCount(5);
    phraseTable_->setHorizontalHeaderLabels(
        {QStringLiteral("用户词组"), QStringLiteral("完整拼音"),
         QStringLiteral("优先级"), QStringLiteral("有效次数"),
         QStringLiteral("最近使用")});
    phraseTable_->horizontalHeader()->setSectionResizeMode(
        0, QHeaderView::Stretch);
    phraseTable_->horizontalHeader()->setSectionResizeMode(
        1, QHeaderView::ResizeToContents);
    phraseTable_->horizontalHeader()->setSectionResizeMode(
        2, QHeaderView::ResizeToContents);
    phraseTable_->horizontalHeader()->setSectionResizeMode(
        3, QHeaderView::ResizeToContents);
    phraseTable_->horizontalHeader()->setSectionResizeMode(
        4, QHeaderView::ResizeToContents);
    phraseTable_->verticalHeader()->setVisible(false);
    phraseTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
    phraseTable_->setSelectionMode(QAbstractItemView::SingleSelection);
    phraseTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    phraseTable_->setAlternatingRowColors(true);
    phraseTable_->setShowGrid(false);
    phraseTable_->verticalHeader()->setDefaultSectionSize(34);

    continuationTable_ = new QTableWidget(this);
    continuationTable_->setColumnCount(5);
    continuationTable_->setHorizontalHeaderLabels(
        {QStringLiteral("前词"), QStringLiteral("接续词"),
         QStringLiteral("续写选中"), QStringLiteral("短期权重"),
         QStringLiteral("最近确认")});
    continuationTable_->horizontalHeader()->setSectionResizeMode(
        0, QHeaderView::Stretch);
    continuationTable_->horizontalHeader()->setSectionResizeMode(
        1, QHeaderView::Stretch);
    continuationTable_->horizontalHeader()->setSectionResizeMode(
        2, QHeaderView::ResizeToContents);
    continuationTable_->horizontalHeader()->setSectionResizeMode(
        3, QHeaderView::ResizeToContents);
    continuationTable_->horizontalHeader()->setSectionResizeMode(
        4, QHeaderView::ResizeToContents);
    continuationTable_->verticalHeader()->setVisible(false);
    continuationTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
    continuationTable_->setSelectionMode(QAbstractItemView::SingleSelection);
    continuationTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    continuationTable_->setAlternatingRowColors(true);
    continuationTable_->setShowGrid(false);
    continuationTable_->verticalHeader()->setDefaultSectionSize(34);

    ruleTable_ = new QTableWidget(this);
    ruleTable_->setColumnCount(4);
    ruleTable_->setHorizontalHeaderLabels(
        {QStringLiteral("状态"), QStringLiteral("匹配方式"),
         QStringLiteral("输入中的形式"), QStringLiteral("视同匹配")});
    ruleTable_->horizontalHeader()->setSectionResizeMode(
        0, QHeaderView::ResizeToContents);
    ruleTable_->horizontalHeader()->setSectionResizeMode(
        1, QHeaderView::ResizeToContents);
    ruleTable_->horizontalHeader()->setSectionResizeMode(
        2, QHeaderView::Stretch);
    ruleTable_->horizontalHeader()->setSectionResizeMode(
        3, QHeaderView::Stretch);
    ruleTable_->verticalHeader()->setVisible(false);
    ruleTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
    ruleTable_->setSelectionMode(QAbstractItemView::SingleSelection);
    ruleTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ruleTable_->setAlternatingRowColors(true);
    ruleTable_->setShowGrid(false);
    ruleTable_->verticalHeader()->setDefaultSectionSize(34);
    connect(ruleTable_, &QTableWidget::cellDoubleClicked, this,
            [this](int, int) { editSelectedInputRule(); });

    auto* addButton = new QPushButton(QStringLiteral("新增词条"), this);
    auto* editButton = new QPushButton(QStringLiteral("编辑"), this);
    auto* deleteButton = new QPushButton(QStringLiteral("删除"), this);
    auto* upButton = new QPushButton(QStringLiteral("提高优先级"), this);
    auto* downButton = new QPushButton(QStringLiteral("降低优先级"), this);
    auto* candidateUsageButton =
        new QPushButton(QStringLiteral("调整使用次数"), this);
    candidateUsageButton->setToolTip(
        QStringLiteral("调整总次数或某个具体输入路径的次数偏移。"));
    auto* deletePhraseButton = new QPushButton(QStringLiteral("删除词组"), this);
    auto* phraseUpButton = new QPushButton(QStringLiteral("提高优先级"), this);
    auto* phraseDownButton = new QPushButton(QStringLiteral("降低优先级"), this);
    auto* phraseUsageButton =
        new QPushButton(QStringLiteral("调整使用次数"), this);
    phraseUsageButton->setToolTip(
        QStringLiteral("调整词组总次数或某个具体输入路径的次数偏移。"));
    auto* deleteContinuationButton =
        new QPushButton(QStringLiteral("删除关系"), this);
    auto* clearContinuationsButton =
        new QPushButton(QStringLiteral("清空全部"), this);
    auto* addRuleButton = new QPushButton(QStringLiteral("新增规则"), this);
    auto* editRuleButton = new QPushButton(QStringLiteral("编辑"), this);
    auto* toggleRuleButton = new QPushButton(QStringLiteral("启用 / 停用"), this);
    auto* deleteRuleButton = new QPushButton(QStringLiteral("删除"), this);
    auto* ruleUpButton = new QPushButton(QStringLiteral("上移"), this);
    auto* ruleDownButton = new QPushButton(QStringLiteral("下移"), this);
    auto* reloadButton = new QPushButton(QStringLiteral("重新加载词库"), this);
    auto* dataButton = new QPushButton(QStringLiteral("打开数据目录"), this);
    auto* quitButton = new QPushButton(QStringLiteral("退出程序"), this);
    quitButton->setObjectName(QStringLiteral("dangerButton"));

    connect(addButton, &QPushButton::clicked, this, &SettingsWindow::addCandidate);
    connect(editButton, &QPushButton::clicked, this,
            &SettingsWindow::editSelectedCandidate);
    connect(deleteButton, &QPushButton::clicked, this,
            &SettingsWindow::deleteSelectedCandidate);
    connect(upButton, &QPushButton::clicked, this,
            [this] { changeSelectedPriority(5); });
    connect(downButton, &QPushButton::clicked, this,
            [this] { changeSelectedPriority(-5); });
    connect(candidateUsageButton, &QPushButton::clicked, this,
            &SettingsWindow::adjustSelectedCandidateUsage);
    connect(deletePhraseButton, &QPushButton::clicked, this,
            &SettingsWindow::deleteSelectedPhrase);
    connect(phraseUpButton, &QPushButton::clicked, this,
            [this] { changeSelectedPhrasePriority(5); });
    connect(phraseDownButton, &QPushButton::clicked, this,
            [this] { changeSelectedPhrasePriority(-5); });
    connect(phraseUsageButton, &QPushButton::clicked, this,
            &SettingsWindow::adjustSelectedPhraseUsage);
    connect(deleteContinuationButton, &QPushButton::clicked, this,
            &SettingsWindow::deleteSelectedContinuation);
    connect(clearContinuationsButton, &QPushButton::clicked, this,
            &SettingsWindow::clearContinuations);
    connect(addRuleButton, &QPushButton::clicked, this,
            &SettingsWindow::addInputRule);
    connect(editRuleButton, &QPushButton::clicked, this,
            &SettingsWindow::editSelectedInputRule);
    connect(toggleRuleButton, &QPushButton::clicked, this,
            &SettingsWindow::toggleSelectedInputRule);
    connect(deleteRuleButton, &QPushButton::clicked, this,
            &SettingsWindow::deleteSelectedInputRule);
    connect(ruleUpButton, &QPushButton::clicked, this,
            [this] { moveSelectedInputRule(-1); });
    connect(ruleDownButton, &QPushButton::clicked, this,
            [this] { moveSelectedInputRule(1); });
    connect(reloadButton, &QPushButton::clicked, this,
            &SettingsWindow::reloadRequested);
    connect(dataButton, &QPushButton::clicked, this,
            &SettingsWindow::openDataRequested);
    connect(quitButton, &QPushButton::clicked, this, &SettingsWindow::quitRequested);

    auto* primaryActions = new QHBoxLayout;
    primaryActions->setSpacing(8);
    primaryActions->addWidget(addButton);
    primaryActions->addWidget(editButton);
    primaryActions->addWidget(deleteButton);
    primaryActions->addSpacing(12);
    primaryActions->addWidget(upButton);
    primaryActions->addWidget(downButton);
    primaryActions->addWidget(candidateUsageButton);
    primaryActions->addStretch(1);

    auto* phraseActions = new QHBoxLayout;
    phraseActions->setSpacing(8);
    phraseActions->addWidget(deletePhraseButton);
    phraseActions->addSpacing(12);
    phraseActions->addWidget(phraseUpButton);
    phraseActions->addWidget(phraseDownButton);
    phraseActions->addWidget(phraseUsageButton);
    phraseActions->addStretch(1);

    auto* continuationActions = new QHBoxLayout;
    continuationActions->setSpacing(8);
    continuationActions->addWidget(deleteContinuationButton);
    continuationActions->addWidget(clearContinuationsButton);
    continuationActions->addStretch(1);

    auto* ruleActions = new QHBoxLayout;
    ruleActions->setSpacing(8);
    ruleActions->addWidget(addRuleButton);
    ruleActions->addWidget(editRuleButton);
    ruleActions->addWidget(toggleRuleButton);
    ruleActions->addWidget(deleteRuleButton);
    ruleActions->addSpacing(12);
    ruleActions->addWidget(ruleUpButton);
    ruleActions->addWidget(ruleDownButton);
    ruleActions->addStretch(1);

    auto* candidatePage = new QWidget(this);
    auto* candidateLayout = new QVBoxLayout(candidatePage);
    candidateLayout->setContentsMargins(10, 12, 10, 10);
    candidateLayout->setSpacing(10);
    auto* candidateSearchLayout = new QHBoxLayout;
    candidateSearchLayout->setSpacing(10);
    candidateSearchLayout->addWidget(candidateSearchEdit_, 1);
    candidateSearchLayout->addWidget(candidateSearchCountLabel_, 0);
    candidateLayout->addLayout(candidateSearchLayout);
    candidateLayout->addWidget(table_, 1);
    candidateLayout->addLayout(primaryActions);

    auto* phrasePage = new QWidget(this);
    auto* phraseLayout = new QVBoxLayout(phrasePage);
    phraseLayout->setContentsMargins(10, 12, 10, 10);
    phraseLayout->setSpacing(10);
    phraseLayout->addWidget(phraseTable_, 1);
    phraseLayout->addLayout(phraseActions);

    auto* continuationPage = new QWidget(this);
    auto* continuationLayout = new QVBoxLayout(continuationPage);
    continuationLayout->setContentsMargins(10, 12, 10, 10);
    continuationLayout->setSpacing(10);
    auto* continuationHint = new QLabel(
        QStringLiteral(
            "连续确认两个中文词后，这里会出现前词与接续词的关系。"
            "“续写选中”只在候选栏里实际选择续写时增加；"
            "删除关系不会修改单字词库或用户词组。"),
        continuationPage);
    continuationHint->setObjectName(QStringLiteral("hintLabel"));
    continuationHint->setWordWrap(true);
    continuationLayout->addWidget(continuationHint);
    continuationLayout->addWidget(continuationTable_, 1);
    continuationLayout->addLayout(continuationActions);

    auto* rulePage = new QWidget(this);
    auto* ruleLayout = new QVBoxLayout(rulePage);
    ruleLayout->setContentsMargins(10, 12, 10, 10);
    ruleLayout->setSpacing(10);
    auto* ruleHint = new QLabel(
        QStringLiteral(
            "把输入的左侧形式视同右侧形式来做单音节匹配。规则按从上到下的顺序"
            "执行，不修改词库；原始输入、光标位置和消耗长度都保持原样。"),
        rulePage);
    ruleHint->setObjectName(QStringLiteral("hintLabel"));
    ruleHint->setWordWrap(true);
    ruleLayout->addWidget(ruleHint);
    ruleLayout->addWidget(ruleTable_, 1);
    ruleLayout->addLayout(ruleActions);

    auto* tabs = new QTabWidget(this);
    tabs->addTab(candidatePage, QStringLiteral("单字词库"));
    tabs->addTab(phrasePage, QStringLiteral("用户词组"));
    tabs->addTab(continuationPage, QStringLiteral("连锁续写"));
    tabs->addTab(rulePage, QStringLiteral("输入改写"));

    auto* secondaryActions = new QHBoxLayout;
    secondaryActions->setSpacing(8);
    secondaryActions->addWidget(reloadButton);
    secondaryActions->addWidget(dataButton);
    secondaryActions->addStretch(1);
    secondaryActions->addWidget(quitButton);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 22);
    layout->setSpacing(14);
    layout->addLayout(header);
    layout->addWidget(stateLabel_);
    layout->addWidget(shortcut);
    layout->addSpacing(4);
    layout->addWidget(summaryLabel_);
    layout->addLayout(completionOptions);
    layout->addWidget(tabs, 1);
    layout->addLayout(secondaryActions);

    setStyleSheet(QStringLiteral(R"(
        QWidget {
            background: #f4f4f0;
            color: #1c2823;
            font-family: "Microsoft YaHei UI";
            font-size: 13px;
        }
        QLabel#title {
            font-size: 25px;
            font-weight: 700;
            color: #17251f;
        }
        QLabel#subtitle {
            color: #6f7d75;
            font-size: 12px;
        }
        QLabel#stateLabel {
            color: #69776f;
            background: #ebece7;
            border-left: 3px solid #9ca8a1;
            padding: 9px 12px;
        }
        QLabel#stateLabel[active="true"] {
            color: #145e4d;
            background: #e2efe9;
            border-left: 3px solid #1a6b58;
        }
        QLabel#shortcut {
            color: #647169;
            background: #f0f1ed;
            padding: 8px 11px;
            border: 1px solid #d9ddd8;
        }
        QLabel#summary {
            color: #59665f;
            font-weight: 600;
        }
        QLabel#hintLabel {
            color: #6d7b74;
        }
        QLabel#candidateSearchCount {
            color: #6d7b74;
            min-width: 110px;
        }
        QCheckBox {
            color: #44534b;
            spacing: 8px;
        }
        QCheckBox::indicator {
            width: 15px;
            height: 15px;
        }
        QCheckBox::indicator:unchecked {
            background: #fbfbf8;
            border: 1px solid #9eaaa3;
        }
        QCheckBox::indicator:checked {
            background: #1a6b58;
            border: 1px solid #1a6b58;
        }
        QPushButton {
            background: #fbfbf8;
            border: 1px solid #cfd5d0;
            padding: 7px 13px;
            color: #26342d;
        }
        QPushButton:hover {
            background: #f0f4f1;
            border-color: #9eaea5;
        }
        QPushButton:pressed {
            background: #e5ece7;
        }
        QPushButton#toggleButton {
            background: #fbfbf8;
            border: 1px solid #aab6af;
            font-weight: 600;
            padding: 9px 16px;
        }
        QPushButton#toggleButton[active="true"] {
            background: #1a6b58;
            border-color: #1a6b58;
            color: white;
        }
        QPushButton#dangerButton {
            color: #9c3f31;
            border-color: #d6b9b4;
        }
        QTableWidget {
            background: #fbfbf8;
            alternate-background-color: #f4f5f1;
            border: 1px solid #d4d9d4;
            selection-background-color: #dcebe4;
            selection-color: #17251f;
            gridline-color: transparent;
        }
        QTabWidget::pane {
            border: 1px solid #d4d9d4;
            background: #fbfbf8;
        }
        QTabBar::tab {
            background: #e9ebe6;
            color: #59665f;
            border: 1px solid #d4d9d4;
            border-bottom: none;
            padding: 8px 18px;
            margin-right: 2px;
        }
        QTabBar::tab:selected {
            background: #fbfbf8;
            color: #1a6b58;
            font-weight: 600;
        }
        QTabBar::tab:hover:!selected {
            background: #eff2ed;
        }
        QHeaderView::section {
            background: #e9ebe6;
            color: #536159;
            border: none;
            border-bottom: 1px solid #d1d6d1;
            padding: 8px 7px;
            font-weight: 600;
        }
        QTableWidget::item {
            padding: 5px;
            border-bottom: 1px solid #eceeea;
        }
        QLineEdit, QSpinBox {
            background: #fbfbf8;
            border: 1px solid #cbd2cc;
            padding: 6px 8px;
            selection-background-color: #2b7b66;
        }
        QLineEdit:focus, QSpinBox:focus {
            border-color: #2b7b66;
        }
    )"));
}

void SettingsWindow::refreshStateLabel() {
    if (stateLabel_ == nullptr) {
        return;
    }

    const auto mode =
        chineseMode_ ? QStringLiteral("中文模式") : QStringLiteral("英文模式");
    QString punctuation;
    switch (punctuationMode_) {
    case PunctuationMode::FollowLanguage:
        punctuation =
            chineseMode_ ? QStringLiteral("标点跟随语言（中文标点）")
                         : QStringLiteral("标点跟随语言（英文标点）");
        break;
    case PunctuationMode::Chinese:
        punctuation = QStringLiteral("固定中文标点");
        break;
    case PunctuationMode::English:
        punctuation = QStringLiteral("固定英文标点");
        break;
    }
    stateLabel_->setText(
        active_
            ? QStringLiteral("正在接管输入，当前为%1、%2，候选窗不会抢走目标窗口焦点。")
                  .arg(mode, punctuation)
            : QStringLiteral("当前放行所有普通输入；按 Ctrl+Alt+Space 接管，Shift 切换中英文。"));
}

void SettingsWindow::addCandidate() {
    if (repository_ == nullptr) {
        return;
    }
    CandidateDefinition initial;
    initial.basePriority = 10;
    CandidateEditorDialog dialog(this, initial);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const auto candidate = dialog.candidate();
    repository_->addCandidate(candidate);
    const int candidateIndex = repository_->candidates().size() - 1;
    emit dictionaryEdited();
    if (candidateSearchEdit_ != nullptr) {
        const QSignalBlocker blocker(candidateSearchEdit_);
        candidateSearchEdit_->setText(candidate.text);
    }
    refreshTable();
    selectCandidateIndex(candidateIndex);
}

void SettingsWindow::editSelectedCandidate() {
    const int row = selectedRow();
    if (repository_ == nullptr || row < 0 ||
        row >= repository_->candidates().size()) {
        return;
    }

    CandidateEditorDialog dialog(this, repository_->candidates().at(row));
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    auto candidate = dialog.candidate();
    candidate.sortOrder = repository_->candidates().at(row).sortOrder;
    repository_->updateCandidate(row, candidate);
    emit dictionaryEdited();
    refreshTable();
    selectCandidateIndex(row);
}

void SettingsWindow::deleteSelectedCandidate() {
    const int row = selectedRow();
    if (repository_ == nullptr || row < 0) {
        return;
    }

    const auto text = repository_->candidates().at(row).text;
    const auto answer = QMessageBox::question(
        this, QStringLiteral("删除词条"),
        QStringLiteral("确定删除“%1”吗？用户学习记录会保留，但词条将不再出现。")
            .arg(text));
    if (answer != QMessageBox::Yes) {
        return;
    }

    repository_->removeCandidate(row);
    emit dictionaryEdited();
    refreshTable();
}

void SettingsWindow::changeSelectedPriority(int delta) {
    const int row = selectedRow();
    if (repository_ == nullptr || row < 0) {
        return;
    }
    auto candidate = repository_->candidates().at(row);
    candidate.basePriority = std::clamp(candidate.basePriority + delta, 0, 1000);
    repository_->updateCandidate(row, candidate);
    emit dictionaryEdited();
    refreshTable();
    selectCandidateIndex(row);
}

void SettingsWindow::adjustSelectedCandidateUsage() {
    const int row = selectedRow();
    if (preferences_ == nullptr || inputRoutes_ == nullptr ||
        repository_ == nullptr || row < 0 ||
        row >= repository_->candidates().size()) {
        return;
    }

    const auto candidate = repository_->candidates().at(row);
    const auto& stats =
        preferences_->statsFor(candidate.text, candidate.pinyin);
    QVector<UsageAdjustmentDialog::RouteEntry> routes;
    for (auto iterator = inputRoutes_->allStats().cbegin();
         iterator != inputRoutes_->allStats().cend(); ++iterator) {
        const auto& route = iterator.value();
        if (route.text.trimmed() != candidate.text.trimmed() ||
            normalizedSearchText(route.pinyin) !=
                normalizedSearchText(candidate.pinyin)) {
            continue;
        }
        UsageAdjustmentDialog::RouteEntry entry;
        entry.key = iterator.key();
        entry.rawInput = route.rawInput;
        entry.selectionCount = route.selectionCount;
        entry.selectionCountOffset = route.selectionCountOffset;
        routes.append(entry);
    }
    std::stable_sort(
        routes.begin(), routes.end(),
        [](const auto& left, const auto& right) {
            if (left.rawInput != right.rawInput) {
                return left.rawInput < right.rawInput;
            }
            return left.key < right.key;
        });

    UsageAdjustmentDialog dialog(
        this, candidate.text, candidate.pinyin, stats.selectionCount,
        stats.selectionCountOffset, routes);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    bool changed = false;
    const int globalOffset = dialog.globalSelectionCountOffset();
    if (globalOffset != stats.selectionCountOffset &&
        preferences_->setSelectionCountOffset(
            candidate.text, candidate.pinyin, globalOffset)) {
        changed = true;
    }

    const auto routeOffsets = dialog.routeSelectionCountOffsets();
    for (const auto& route : routes) {
        const int offset = routeOffsets.value(route.key, route.selectionCountOffset);
        if (offset != route.selectionCountOffset &&
            inputRoutes_->setSelectionCountOffset(route.key, offset)) {
            changed = true;
        }
    }
    if (!changed) {
        return;
    }

    emit usageStatsEdited();
    refreshTable();
    selectCandidateIndex(row);
}

void SettingsWindow::deleteSelectedPhrase() {
    const int row = selectedPhraseRow();
    if (userPhrases_ == nullptr || row < 0 ||
        row >= userPhrases_->phrases().size()) {
        return;
    }

    const auto text = userPhrases_->phrases().at(row).text;
    const auto answer = QMessageBox::question(
        this, QStringLiteral("删除用户词组"),
        QStringLiteral("确定删除“%1”吗？删除后，只有再次完整输入该序列时才会重新生成。")
            .arg(text));
    if (answer != QMessageBox::Yes) {
        return;
    }

    userPhrases_->removePhrase(row);
    emit phrasesEdited();
    refreshPhrases();
}

void SettingsWindow::changeSelectedPhrasePriority(int delta) {
    const int row = selectedPhraseRow();
    if (userPhrases_ == nullptr || row < 0 ||
        row >= userPhrases_->phrases().size()) {
        return;
    }
    const int priority =
        std::clamp(userPhrases_->phrases().at(row).basePriority + delta,
                   0, 1000);
    if (!userPhrases_->setBasePriority(row, priority)) {
        return;
    }
    emit phrasesEdited();
    refreshPhrases();
    phraseTable_->selectRow(row);
}

void SettingsWindow::adjustSelectedPhraseUsage() {
    const int row = selectedPhraseRow();
    if (userPhrases_ == nullptr || inputRoutes_ == nullptr || row < 0 ||
        row >= userPhrases_->phrases().size()) {
        return;
    }

    const auto phrase = userPhrases_->phrases().at(row);
    QVector<UsageAdjustmentDialog::RouteEntry> routes;
    for (auto iterator = inputRoutes_->allStats().cbegin();
         iterator != inputRoutes_->allStats().cend(); ++iterator) {
        const auto& route = iterator.value();
        if (route.text.trimmed() != phrase.text.trimmed() ||
            normalizedSearchText(route.pinyin) !=
                normalizedSearchText(phrase.pinyin)) {
            continue;
        }
        UsageAdjustmentDialog::RouteEntry entry;
        entry.key = iterator.key();
        entry.rawInput = route.rawInput;
        entry.selectionCount = route.selectionCount;
        entry.selectionCountOffset = route.selectionCountOffset;
        routes.append(entry);
    }
    std::stable_sort(
        routes.begin(), routes.end(),
        [](const auto& left, const auto& right) {
            if (left.rawInput != right.rawInput) {
                return left.rawInput < right.rawInput;
            }
            return left.key < right.key;
        });

    UsageAdjustmentDialog dialog(
        this, phrase.text, phrase.pinyin, phrase.selectionCount,
        phrase.selectionCountOffset, routes);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    bool changed = false;
    const int globalOffset = dialog.globalSelectionCountOffset();
    if (globalOffset != phrase.selectionCountOffset &&
        userPhrases_->setSelectionCountOffset(
            phrase.text, phrase.pinyin, globalOffset)) {
        changed = true;
    }

    const auto routeOffsets = dialog.routeSelectionCountOffsets();
    for (const auto& route : routes) {
        const int offset = routeOffsets.value(route.key, route.selectionCountOffset);
        if (offset != route.selectionCountOffset &&
            inputRoutes_->setSelectionCountOffset(route.key, offset)) {
            changed = true;
        }
    }
    if (!changed) {
        return;
    }

    emit usageStatsEdited();
    refreshPhrases();
    phraseTable_->selectRow(row);
}

void SettingsWindow::deleteSelectedContinuation() {
    const int row = selectedContinuationRow();
    if (continuations_ == nullptr || row < 0) {
        return;
    }
    const auto pairs = continuations_->allPairs();
    if (row >= pairs.size()) {
        return;
    }

    const auto pair = pairs.at(row);
    const auto answer = QMessageBox::question(
        this, QStringLiteral("删除连锁续写关系"),
        QStringLiteral("确定删除“%1 → %2”吗？")
            .arg(pair.fromText, pair.toText));
    if (answer != QMessageBox::Yes) {
        return;
    }

    if (continuations_->removePair(pair.fromText, pair.toText)) {
        emit continuationsEdited();
    }
}

void SettingsWindow::clearContinuations() {
    if (continuations_ == nullptr || continuations_->pairCount() == 0) {
        return;
    }
    const auto answer = QMessageBox::question(
        this, QStringLiteral("清空连锁续写"),
        QStringLiteral("确定删除全部 %1 对连锁续写关系吗？")
            .arg(continuations_->pairCount()));
    if (answer != QMessageBox::Yes) {
        return;
    }

    if (continuations_->clearPairs() > 0) {
        emit continuationsEdited();
    }
}

void SettingsWindow::addInputRule() {
    if (inputRules_ == nullptr) {
        return;
    }

    InputRuleEditorDialog dialog(this, InputRule{});
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    inputRules_->rules().append(dialog.rule());
    emit rulesEdited();
    refreshTable();
    ruleTable_->selectRow(ruleTable_->rowCount() - 1);
    ruleTable_->scrollToBottom();
}

void SettingsWindow::editSelectedInputRule() {
    const int row = selectedRuleRow();
    if (inputRules_ == nullptr || row < 0 ||
        row >= inputRules_->rules().size()) {
        return;
    }

    const auto initial = inputRules_->rules().at(row);
    InputRuleEditorDialog dialog(this, initial);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    auto rule = dialog.rule();
    rule.enabled = initial.enabled;
    inputRules_->rules()[row] = rule;
    emit rulesEdited();
    refreshTable();
    ruleTable_->selectRow(row);
}

void SettingsWindow::deleteSelectedInputRule() {
    const int row = selectedRuleRow();
    if (inputRules_ == nullptr || row < 0 ||
        row >= inputRules_->rules().size()) {
        return;
    }

    const auto& rule = inputRules_->rules().at(row);
    const auto answer = QMessageBox::question(
        this, QStringLiteral("删除输入改写规则"),
        QStringLiteral("确定删除“%1 → %2”吗？").arg(rule.from, rule.to));
    if (answer != QMessageBox::Yes) {
        return;
    }

    inputRules_->rules().removeAt(row);
    emit rulesEdited();
    refreshTable();
}

void SettingsWindow::toggleSelectedInputRule() {
    const int row = selectedRuleRow();
    if (inputRules_ == nullptr || row < 0 ||
        row >= inputRules_->rules().size()) {
        return;
    }

    auto& rule = inputRules_->rules()[row];
    rule.enabled = !rule.enabled;
    emit rulesEdited();
    refreshTable();
    ruleTable_->selectRow(row);
}

void SettingsWindow::moveSelectedInputRule(int offset) {
    const int row = selectedRuleRow();
    if (inputRules_ == nullptr || row < 0 ||
        row >= inputRules_->rules().size()) {
        return;
    }
    const int targetRow = row + offset;
    if (targetRow < 0 || targetRow >= inputRules_->rules().size()) {
        return;
    }

    inputRules_->rules().swapItemsAt(row, targetRow);
    emit rulesEdited();
    refreshTable();
    ruleTable_->selectRow(targetRow);
}

int SettingsWindow::selectedRow() const {
    if (table_ == nullptr || candidateIndicesByRow_.isEmpty()) {
        return -1;
    }
    const int row = table_->currentRow();
    return row >= 0 && row < candidateIndicesByRow_.size()
               ? candidateIndicesByRow_.at(row)
               : -1;
}

int SettingsWindow::selectedPhraseRow() const {
    return phraseTable_ != nullptr ? phraseTable_->currentRow() : -1;
}

int SettingsWindow::selectedContinuationRow() const {
    return continuationTable_ != nullptr
               ? continuationTable_->currentRow()
               : -1;
}

int SettingsWindow::selectedRuleRow() const {
    return ruleTable_ != nullptr ? ruleTable_->currentRow() : -1;
}

}  // namespace private_ime

