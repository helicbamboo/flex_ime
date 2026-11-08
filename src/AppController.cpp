#include "AppController.h"

#include "platform/CaretLocator.h"
#include "platform/TextInjector.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QGuiApplication>
#include <QMessageBox>
#include <QScreen>
#include <QSet>
#include <QSettings>
#include <QTimer>
#include <QUrl>

#include <windows.h>

#include <algorithm>
#include <cmath>

namespace private_ime {

namespace {

constexpr int kPageSize = 8;
constexpr int kSuffixPageSize = 8;
constexpr int kMaxRawLength = 64;
constexpr qint64 kContinuationChainTimeoutMs = 120000;
constexpr int kLearningSaveDelayMs = 600;

bool isLetterKey(std::uint32_t virtualKey) {
    return virtualKey >= 'A' && virtualKey <= 'Z';
}

bool isShiftKey(std::uint32_t virtualKey) {
    return virtualKey == VK_SHIFT || virtualKey == VK_LSHIFT ||
           virtualKey == VK_RSHIFT;
}

bool isNumberKey(std::uint32_t virtualKey) {
    return virtualKey >= '1' && virtualKey <= '8';
}

PunctuationMode nextPunctuationMode(PunctuationMode mode) {
    switch (mode) {
    case PunctuationMode::FollowLanguage:
        return PunctuationMode::Chinese;
    case PunctuationMode::Chinese:
        return PunctuationMode::English;
    case PunctuationMode::English:
        return PunctuationMode::FollowLanguage;
    }
    return PunctuationMode::FollowLanguage;
}

QString chinesePunctuationFor(const KeyStroke& stroke) {
    if (stroke.shiftDown) {
        switch (stroke.virtualKey) {
        case '1':
            return QStringLiteral("！");
        case '2':
            return QStringLiteral("＠");
        case '3':
            return QStringLiteral("＃");
        case '4':
            return QStringLiteral("￥");
        case '5':
            return QStringLiteral("％");
        case '6':
            return QStringLiteral("……");
        case '7':
            return QStringLiteral("＆");
        case '8':
            return QStringLiteral("＊");
        case '9':
            return QStringLiteral("（");
        case '0':
            return QStringLiteral("）");
        default:
            break;
        }
    }

    switch (stroke.virtualKey) {
    case VK_OEM_COMMA:
        return stroke.shiftDown ? QStringLiteral("《") : QStringLiteral("，");
    case VK_OEM_PERIOD:
        return stroke.shiftDown ? QStringLiteral("》") : QStringLiteral("。");
    case VK_OEM_1:
        return stroke.shiftDown ? QStringLiteral("：") : QStringLiteral("；");
    case VK_OEM_2:
        return stroke.shiftDown ? QStringLiteral("？") : QStringLiteral("、");
    case VK_OEM_3:
        return stroke.shiftDown ? QStringLiteral("～") : QStringLiteral("·");
    case VK_OEM_4:
        return stroke.shiftDown ? QStringLiteral("「") : QStringLiteral("【");
    case VK_OEM_5:
        return stroke.shiftDown ? QStringLiteral("｜") : QStringLiteral("、");
    case VK_OEM_6:
        return stroke.shiftDown ? QStringLiteral("」") : QStringLiteral("】");
    case VK_OEM_PLUS:
        return stroke.shiftDown ? QStringLiteral("＋") : QStringLiteral("＝");
    case VK_OEM_MINUS:
        return stroke.shiftDown ? QStringLiteral("—") : QStringLiteral("－");
    default:
        return {};
    }
}

}  // namespace

AppController::AppController(QObject* parent)
    : QObject(parent),
      ranking_(repository_, preferences_),
      keyboardCapture_(this),
      mouseCapture_(this),
      trayController_(this) {
    continuationChainTimer_.setSingleShot(true);
    connect(&continuationChainTimer_, &QTimer::timeout, this, [this] {
        breakContinuationChain();
        removeContinuationSuggestions();
        scheduleUiRefresh();
    });
    learningSaveTimer_.setSingleShot(true);
    connect(&learningSaveTimer_, &QTimer::timeout, this,
            &AppController::saveScheduledLearningData);
}

AppController::~AppController() {
    shutdown();
}

bool AppController::initialize(bool openSettingsOnStart, bool startActive) {
    const auto dataPath = dataDirectory();
    if (!QDir().mkpath(dataPath)) {
        QMessageBox::critical(nullptr, QStringLiteral("无法启动"),
                              QStringLiteral("无法创建数据目录：%1").arg(dataPath));
        return false;
    }
    const auto dictionaryPath = QDir(dataPath).filePath(QStringLiteral("candidates.json"));
    if (!repository_.load(dictionaryPath)) {
        QMessageBox::critical(nullptr, QStringLiteral("词库加载失败"),
                              repository_.lastError());
        return false;
    }

    const auto preferencePath = QDir(dataPath).filePath(QStringLiteral("user-state.json"));
    if (!preferences_.load(preferencePath)) {
        QMessageBox::warning(
            nullptr, QStringLiteral("学习记录损坏"),
            QStringLiteral("无法读取用户学习记录，将使用空记录继续运行：%1")
                .arg(preferences_.lastError()));
    }

    const auto phrasePath = QDir(dataPath).filePath(QStringLiteral("user-phrases.json"));
    if (!userPhrases_.load(phrasePath)) {
        QMessageBox::warning(
            nullptr, QStringLiteral("用户词组库损坏"),
            QStringLiteral("无法读取用户词组库，将使用空词组库继续运行：%1")
                .arg(userPhrases_.lastError()));
    }

    const auto routePath =
        QDir(dataPath).filePath(QStringLiteral("input-route-stats.json"));
    if (!inputRoutes_.load(routePath)) {
        QMessageBox::warning(
            nullptr, QStringLiteral("输入路径记录损坏"),
            QStringLiteral("无法读取输入路径记录，将使用空记录继续运行：%1")
                .arg(inputRoutes_.lastError()));
    }
    if (preferences_.migrateLegacyStats(inputRoutes_, repository_) &&
        !preferences_.save()) {
        QMessageBox::warning(
            nullptr, QStringLiteral("学习记录升级失败"),
            QStringLiteral("旧学习记录未能按读音拆分保存：%1")
                .arg(preferences_.lastError()));
    }

    const auto continuationPath =
        QDir(dataPath).filePath(QStringLiteral("continuations.json"));
    if (!continuations_.load(continuationPath)) {
        QMessageBox::warning(
            nullptr, QStringLiteral("连续词记录损坏"),
            QStringLiteral("无法读取连续词记录，将使用空记录继续运行：%1")
                .arg(continuations_.lastError()));
    }

    const auto rulePath = QDir(dataPath).filePath(QStringLiteral("input-rules.json"));
    if (!inputRules_.load(rulePath)) {
        QMessageBox::warning(
            nullptr, QStringLiteral("输入改写规则损坏"),
            QStringLiteral("无法读取输入改写规则，将使用空规则继续运行：%1")
                .arg(inputRules_.lastError()));
    }

    candidateWindow_.hide();
    phraseCompletionEnabled_ = QSettings().value(
        QStringLiteral("ranking/phraseCompletionEnabled"), true).toBool();
    suffixSuggestionsEnabled_ = QSettings().value(
        QStringLiteral("ranking/suffixSuggestionsEnabled"), true).toBool();
    continuationSuggestionsEnabled_ = QSettings().value(
        QStringLiteral("ranking/continuationSuggestionsEnabled"), true).toBool();
    settingsWindow_.setDataSources(
        &repository_, &preferences_, &userPhrases_, &inputRules_,
        &inputRoutes_, &continuations_);
    settingsWindow_.setWindowIcon(TrayController::applicationIcon());
    settingsWindow_.setActive(false);
    settingsWindow_.setInputMode(chineseMode_);
    settingsWindow_.setPunctuationMode(punctuationMode_);
    settingsWindow_.setPhraseCompletionEnabled(phraseCompletionEnabled_);
    settingsWindow_.setSuffixSuggestionsEnabled(
        suffixSuggestionsEnabled_);
    settingsWindow_.setContinuationSuggestionsEnabled(
        continuationSuggestionsEnabled_);

    connect(&settingsWindow_, &SettingsWindow::activeToggleRequested,
            this, &AppController::setActive);
    connect(&settingsWindow_, &SettingsWindow::dictionaryEdited,
            this, &AppController::saveDictionary);
    connect(&settingsWindow_, &SettingsWindow::phrasesEdited,
            this, &AppController::saveUserPhrases);
    connect(&settingsWindow_, &SettingsWindow::rulesEdited,
            this, &AppController::saveInputRules);
    connect(&settingsWindow_, &SettingsWindow::usageStatsEdited,
            this, &AppController::saveUsageStats);
    connect(&settingsWindow_, &SettingsWindow::continuationsEdited,
            this, &AppController::saveContinuations);
    connect(&settingsWindow_,
            &SettingsWindow::phraseCompletionEnabledChanged, this,
            [this](bool enabled) {
                if (phraseCompletionEnabled_ == enabled) {
                    return;
                }
                phraseCompletionEnabled_ = enabled;
                QSettings().setValue(
                    QStringLiteral("ranking/phraseCompletionEnabled"),
                    enabled);
                if (!rawInput_.isEmpty()) {
                    refreshMatches();
                }
                scheduleUiRefresh();
            });
    connect(&settingsWindow_,
            &SettingsWindow::suffixSuggestionsEnabledChanged, this,
            [this](bool enabled) {
                if (suffixSuggestionsEnabled_ == enabled) {
                    return;
                }
                suffixSuggestionsEnabled_ = enabled;
                QSettings().setValue(
                    QStringLiteral("ranking/suffixSuggestionsEnabled"),
                    enabled);
                if (!enabled) {
                    clearSuffixSuggestions();
                    scheduleUiRefresh();
                }
            });
    connect(&settingsWindow_,
            &SettingsWindow::continuationSuggestionsEnabledChanged, this,
            [this](bool enabled) {
                if (continuationSuggestionsEnabled_ == enabled) {
                    return;
                }
                continuationSuggestionsEnabled_ = enabled;
                QSettings().setValue(
                    QStringLiteral("ranking/continuationSuggestionsEnabled"),
                    enabled);
                if (!enabled) {
                    breakContinuationChain();
                    removeContinuationSuggestions();
                    scheduleUiRefresh();
                } else if (rawInput_.isEmpty() &&
                           !lastConfirmedWord_.isEmpty()) {
                    refreshSuffixSuggestions(
                        lastConfirmedWord_, lastConfirmedWordWindow_);
                }
            });
    connect(&settingsWindow_, &SettingsWindow::reloadRequested,
            this, &AppController::reloadDictionary);
    connect(&settingsWindow_, &SettingsWindow::openDataRequested,
            this, &AppController::openDataDirectory);
    connect(&settingsWindow_, &SettingsWindow::quitRequested,
            qApp, &QCoreApplication::quit);

    connect(&candidateWindow_, &CandidateWindow::suffixDismissRequested,
            this, [this] {
                if (suffixSuggestions_.isEmpty()) {
                    return;
                }
                breakContinuationChain();
                clearSuffixSuggestions();
                scheduleUiRefresh();
            });

    connect(&inputToolbarWindow_, &InputToolbarWindow::activeToggleRequested,
            this, [this] { setActive(!active_); });
    connect(&inputToolbarWindow_,
            &InputToolbarWindow::chineseModeToggleRequested, this,
            [this] { setChineseMode(!chineseMode_); });
    connect(&inputToolbarWindow_,
            &InputToolbarWindow::punctuationModeToggleRequested, this,
            [this] {
                setPunctuationMode(nextPunctuationMode(punctuationMode_));
            });
    connect(&inputToolbarWindow_, &InputToolbarWindow::settingsRequested,
            this, &AppController::showSettings);

    connect(&trayController_, &TrayController::openSettingsRequested,
            this, &AppController::showSettings);
    connect(&trayController_, &TrayController::toggleInputRequested,
            this, [this] { setActive(!active_); });
    connect(&trayController_, &TrayController::quitRequested,
            qApp, &QCoreApplication::quit);

    if (!keyboardCapture_.start(
            [this](const KeyStroke& stroke) { return handleKey(stroke); })) {
        QMessageBox::critical(
            nullptr, QStringLiteral("无法安装键盘钩子"),
            QStringLiteral("Windows 拒绝安装全局键盘钩子，程序无法接管输入。"));
        return false;
    }
    if (!mouseCapture_.start([this] {
            QMetaObject::invokeMethod(
                this,
                [this] {
                    if (suffixSuggestions_.isEmpty() &&
                        lastConfirmedWord_.isEmpty()) {
                        return;
                    }
                    breakContinuationChain();
                    if (!suffixSuggestions_.isEmpty()) {
                        clearSuffixSuggestions();
                        scheduleUiRefresh();
                    }
                },
                Qt::QueuedConnection);
        })) {
        QMessageBox::warning(
            nullptr, QStringLiteral("无法安装鼠标钩子"),
            QStringLiteral("续写状态下点击其他位置时将无法自动取消续写。"));
    }

    trayController_.show();
    trayController_.setActive(false);
    trayController_.setInputMode(chineseMode_);
    trayController_.setPunctuationMode(punctuationMode_);
    inputToolbarWindow_.setState(
        active_, chineseMode_, punctuationMode_);
    inputToolbarWindow_.showPersistent();
    applyExternalState();

    initialized_ = true;
    if (openSettingsOnStart) {
        showSettings();
    }
    if (startActive) {
        setActive(true);
    }
    return true;
}

void AppController::setActive(bool active) {
    if (active_ == active) {
        return;
    }
    active_ = active;
    resetShiftTap();
    breakContinuationChain();
    clearSuffixSuggestions();
    clearComposition();
    scheduleUiRefresh();
    QTimer::singleShot(0, this, &AppController::applyExternalState);
}

void AppController::showSettings() {
    breakContinuationChain();
    clearSuffixSuggestions();
    if (settingsWindow_.windowState() & Qt::WindowMinimized) {
        settingsWindow_.setWindowState(
            settingsWindow_.windowState() & ~Qt::WindowMinimized);
    }
    if (settingsWindow_.isVisible()) {
        settingsWindow_.showNormal();
    } else {
        settingsWindow_.show();
    }

    const auto frameCenter = settingsWindow_.frameGeometry().center();
    const auto screen = QGuiApplication::screenAt(frameCenter) != nullptr
                            ? QGuiApplication::screenAt(frameCenter)
                            : QGuiApplication::primaryScreen();
    if (screen != nullptr) {
        const auto available = screen->availableGeometry();
        const auto frame = settingsWindow_.frameGeometry();
        const int x = std::clamp(
            frame.left(), available.left(),
            std::max(available.left(), available.right() - frame.width() + 1));
        const int y = std::clamp(
            frame.top(), available.top(),
            std::max(available.top(), available.bottom() - frame.height() + 1));
        if (QPoint(x, y) != frame.topLeft()) {
            settingsWindow_.move(x, y);
        }
    }

    settingsWindow_.raise();
    settingsWindow_.activateWindow();

    const auto window = reinterpret_cast<HWND>(settingsWindow_.winId());
    SetWindowPos(window, HWND_NOTOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    SetForegroundWindow(window);
}

bool AppController::handleKey(const KeyStroke& stroke) {
    if (stroke.injected) {
        return false;
    }

    if (isShiftKey(stroke.virtualKey)) {
        if (!active_) {
            resetShiftTap();
            return false;
        }

        if (stroke.keyDown) {
            if (shiftTapPending_) {
                if (stroke.virtualKey != shiftTapKey_) {
                    shiftTapCancelled_ = true;
                }
                return false;
            }
            if (stroke.controlDown || stroke.altDown || stroke.windowsDown) {
                return false;
            }
            shiftTapPending_ = true;
            shiftTapCancelled_ = false;
            shiftTapKey_ = stroke.virtualKey;
            return false;
        }

        const bool shouldToggle =
            shiftTapPending_ && !shiftTapCancelled_ &&
            stroke.virtualKey == shiftTapKey_;
        resetShiftTap();
        if (shouldToggle) {
            setChineseMode(!chineseMode_);
        }
        return false;
    }

    if (shiftTapPending_ && stroke.keyDown) {
        shiftTapCancelled_ = true;
    }
    if (!stroke.keyDown) {
        return false;
    }
    if (learningSaveTimer_.isActive()) {
        learningSaveTimer_.start();
    }

    if (stroke.virtualKey == VK_SPACE && stroke.controlDown && stroke.altDown) {
        setActive(!active_);
        return true;
    }

    if (!active_ || stroke.injected) {
        return false;
    }
    if (stroke.controlDown || stroke.altDown || stroke.windowsDown) {
        return false;
    }

    const auto foregroundWindow =
        reinterpret_cast<std::uintptr_t>(GetForegroundWindow());
    if (!lastConfirmedWord_.isEmpty() && lastConfirmedWordWindow_ != 0 &&
        foregroundWindow != lastConfirmedWordWindow_) {
        breakContinuationChain();
    }
    if (!suffixSuggestions_.isEmpty() &&
        foregroundWindow != suffixTargetWindow_) {
        breakContinuationChain();
        clearSuffixSuggestions();
    }
    if (!suffixSuggestions_.isEmpty()) {
        if (isNumberKey(stroke.virtualKey) && !stroke.shiftDown) {
            const int index =
                suffixPage_ * kSuffixPageSize +
                static_cast<int>(stroke.virtualKey - '1');
            if (index < suffixSuggestions_.size()) {
                commitSuffixSuggestion(index);
            } else {
                clearSuffixSuggestions();
            }
            return true;
        }
        if (stroke.virtualKey == VK_LEFT ||
            stroke.virtualKey == VK_RIGHT) {
            if (stroke.virtualKey == VK_LEFT &&
                suffixSelectedIndex_ <= 0) {
                breakContinuationChain();
                clearSuffixSuggestions();
                scheduleUiRefresh();
                return true;
            }
            if (suffixSelectedIndex_ < 0) {
                suffixSelectedIndex_ =
                    stroke.virtualKey == VK_RIGHT
                        ? 0
                        : static_cast<int>(suffixSuggestions_.size()) - 1;
            } else if (stroke.virtualKey == VK_LEFT) {
                suffixSelectedIndex_ =
                    std::max(0, suffixSelectedIndex_ - 1);
            } else {
                suffixSelectedIndex_ = std::min(
                    static_cast<int>(suffixSuggestions_.size()) - 1,
                    suffixSelectedIndex_ + 1);
            }
            suffixPage_ =
                suffixSelectedIndex_ / kSuffixPageSize;
            scheduleUiRefresh();
            return true;
        }
        if (stroke.virtualKey == VK_PRIOR ||
            stroke.virtualKey == VK_NEXT) {
            const int pageCount =
                std::max(1, static_cast<int>(std::ceil(
                                static_cast<double>(
                                    suffixSuggestions_.size()) /
                                kSuffixPageSize)));
            suffixPage_ =
                std::clamp(
                    suffixPage_ +
                        (stroke.virtualKey == VK_PRIOR ? -1 : 1),
                    0, pageCount - 1);
            suffixSelectedIndex_ = suffixPage_ * kSuffixPageSize;
            scheduleUiRefresh();
            return true;
        }
        if (stroke.virtualKey == VK_UP ||
            stroke.virtualKey == VK_RETURN) {
            breakContinuationChain();
            clearSuffixSuggestions();
            scheduleUiRefresh();
            return true;
        }
        if (stroke.virtualKey == VK_SPACE &&
            suffixSelectedIndex_ >= 0) {
            commitSuffixSuggestion(suffixSelectedIndex_);
            return true;
        }
        if (stroke.virtualKey == VK_ESCAPE) {
            clearSuffixSuggestions();
            scheduleUiRefresh();
            return true;
        }
        if (stroke.virtualKey == VK_BACK) {
            breakContinuationChain();
            clearSuffixSuggestions();
            scheduleUiRefresh();
            return true;
        }

        // Any other key leaves suffix-selection mode and is handled normally.
        clearSuffixSuggestions();
    }

    QString punctuation;
    if (effectiveChinesePunctuation()) {
        punctuation = stroke.virtualKey == VK_OEM_7
                          ? takeChineseQuote(stroke.shiftDown)
                          : chinesePunctuationFor(stroke);
    }
    if (!punctuation.isEmpty()) {
        if (rawInput_.isEmpty()) {
            if (!TextInjector::sendText(punctuation)) {
                trayController_.showMessage(
                    QStringLiteral("无法写入标点"),
                    QStringLiteral("目标程序拒绝了模拟键盘输入。"));
            }
            breakContinuationChain();
        } else if (!currentMatches_.isEmpty()) {
            commitCurrentCandidate(punctuation);
        } else {
            clearComposition();
            scheduleUiRefresh();
            if (!TextInjector::sendText(punctuation)) {
                trayController_.showMessage(
                    QStringLiteral("无法写入标点"),
                    QStringLiteral("目标程序拒绝了模拟键盘输入。"));
            }
            breakContinuationChain();
        }
        return true;
    }

    if (!chineseMode_) {
        return false;
    }

    if (isLetterKey(stroke.virtualKey)) {
        if (rawInput_.size() >= kMaxRawLength) {
            return true;
        }
        if (rawInput_.isEmpty()) {
            composeTargetWindow_ =
                reinterpret_cast<std::uintptr_t>(GetForegroundWindow());
            lastCaretAnchor_.reset();
        }
        const int insertPosition =
            std::clamp(compositionCursor_, 0, static_cast<int>(rawInput_.size()));
        rawInput_.insert(
            insertPosition,
            QChar(static_cast<char>('a' + stroke.virtualKey - 'A')));
        compositionCursor_ = insertPosition + 1;
        refreshMatches();
        scheduleUiRefresh();
        return true;
    }

    if (stroke.virtualKey == VK_BACK) {
        if (undoLastStagedSelection()) {
            refreshMatches();
            scheduleUiRefresh();
            return true;
        }
        if (rawInput_.isEmpty()) {
            return false;
        }
        if (compositionCursor_ <= 0) {
            return true;
        }
        const int erasePosition =
            std::min(compositionCursor_,
                     static_cast<int>(rawInput_.size())) -
            1;
        rawInput_.remove(erasePosition, 1);
        compositionCursor_ = erasePosition;
        if (rawInput_.isEmpty()) {
            clearComposition();
            scheduleUiRefresh();
        } else {
            refreshMatches();
            scheduleUiRefresh();
        }
        return true;
    }

    if (stroke.virtualKey == VK_DELETE) {
        if (rawInput_.isEmpty()) {
            return false;
        }
        if (compositionCursor_ >= rawInput_.size()) {
            return true;
        }

        const int erasePosition =
            std::clamp(compositionCursor_, 0,
                       static_cast<int>(rawInput_.size()) - 1);
        rawInput_.remove(erasePosition, 1);
        if (rawInput_.isEmpty()) {
            if (sessionText_.isEmpty()) {
                clearComposition();
                scheduleUiRefresh();
            } else {
                finishStagedComposition();
            }
        } else {
            refreshMatches();
            scheduleUiRefresh();
        }
        return true;
    }

    if (stroke.virtualKey == VK_ESCAPE) {
        breakContinuationChain();
        if (!rawInput_.isEmpty()) {
            clearComposition();
            scheduleUiRefresh();
        } else {
            setActive(false);
        }
        return true;
    }

    if (rawInput_.isEmpty()) {
        return false;
    }

    if (stroke.virtualKey == VK_LEFT) {
        if (!currentMatches_.isEmpty() && compositionCursor_ >= rawInput_.size() &&
            selectedIndex_ > 0) {
            --selectedIndex_;
            page_ = selectedIndex_ / kPageSize;
            scheduleUiRefresh();
            return true;
        }
        if (compositionCursor_ > 0) {
            --compositionCursor_;
            scheduleUiRefresh();
        }
        return true;
    }
    if (stroke.virtualKey == VK_RIGHT) {
        if (compositionCursor_ < rawInput_.size()) {
            ++compositionCursor_;
            scheduleUiRefresh();
            return true;
        }
        if (!currentMatches_.isEmpty() &&
            selectedIndex_ + 1 < currentMatches_.size()) {
            ++selectedIndex_;
            page_ = selectedIndex_ / kPageSize;
            scheduleUiRefresh();
        }
        return true;
    }
    if (stroke.virtualKey == VK_UP || stroke.virtualKey == VK_DOWN) {
        return true;
    }

    if (currentMatches_.isEmpty()) {
        return false;
    }

    if (stroke.virtualKey == VK_PRIOR) {
        page_ = std::max(0, page_ - 1);
        selectedIndex_ = page_ * kPageSize;
        scheduleUiRefresh();
        return true;
    }
    if (stroke.virtualKey == VK_NEXT) {
        const int pageCount =
            std::max(1, static_cast<int>(std::ceil(
                            static_cast<double>(currentMatches_.size()) / kPageSize)));
        page_ = std::min(pageCount - 1, page_ + 1);
        selectedIndex_ = page_ * kPageSize;
        scheduleUiRefresh();
        return true;
    }
    if (isNumberKey(stroke.virtualKey) && !stroke.shiftDown) {
        const int withinPage = static_cast<int>(stroke.virtualKey - '1');
        const int absoluteIndex = page_ * kPageSize + withinPage;
        if (absoluteIndex < static_cast<int>(currentMatches_.size())) {
            selectedIndex_ = absoluteIndex;
            commitCurrentCandidate();
            return true;
        }
        return false;
    }
    if (stroke.virtualKey == VK_SPACE || stroke.virtualKey == VK_RETURN) {
        commitCurrentCandidate();
        return true;
    }

    return false;
}

void AppController::resetShiftTap() {
    shiftTapPending_ = false;
    shiftTapCancelled_ = false;
    shiftTapKey_ = 0;
}

QString AppController::takeChineseQuote(bool doubleQuote) {
    const auto targetWindow =
        reinterpret_cast<std::uintptr_t>(GetForegroundWindow());
    auto& state = quoteStates_[targetWindow];
    bool& nextIsOpening =
        doubleQuote ? state.nextDoubleQuoteIsOpening
                    : state.nextSingleQuoteIsOpening;
    const auto quote =
        doubleQuote ? (nextIsOpening ? QStringLiteral("“")
                                     : QStringLiteral("”"))
                    : (nextIsOpening ? QStringLiteral("‘")
                                     : QStringLiteral("’"));
    nextIsOpening = !nextIsOpening;
    return quote;
}

void AppController::setChineseMode(bool chineseMode) {
    if (chineseMode_ == chineseMode) {
        return;
    }

    breakContinuationChain();
    clearSuffixSuggestions();
    QString pendingRawLetters;
    std::uintptr_t pendingTargetWindow = 0;
    if (chineseMode_ && !chineseMode) {
        pendingRawLetters =
            sessionConsumedParts_.join(QString()) + rawInput_;
        pendingTargetWindow = composeTargetWindow_;
    }

    chineseMode_ = chineseMode;
    clearComposition();
    scheduleUiRefresh();
    if (!initialized_) {
        return;
    }

    if (!pendingRawLetters.isEmpty()) {
        const auto foreground =
            reinterpret_cast<std::uintptr_t>(GetForegroundWindow());
        if (pendingTargetWindow != 0 &&
            foreground != pendingTargetWindow) {
            trayController_.showMessage(
                QStringLiteral("目标窗口已切换"),
                QStringLiteral("待输入字母没有上屏。"));
        } else if (!TextInjector::sendText(pendingRawLetters)) {
            trayController_.showMessage(
                QStringLiteral("无法写入目标窗口"),
                QStringLiteral("待输入字母没有上屏。"));
        }
    }

    settingsWindow_.setInputMode(chineseMode_);
    settingsWindow_.setPunctuationMode(punctuationMode_);
    trayController_.setInputMode(chineseMode_);
    trayController_.setPunctuationMode(punctuationMode_);
    inputToolbarWindow_.setState(
        active_, chineseMode_, punctuationMode_);
}

void AppController::setPunctuationMode(PunctuationMode punctuationMode) {
    if (punctuationMode_ == punctuationMode) {
        return;
    }

    punctuationMode_ = punctuationMode;
    settingsWindow_.setPunctuationMode(punctuationMode_);
    trayController_.setPunctuationMode(punctuationMode_);
    inputToolbarWindow_.setState(
        active_, chineseMode_, punctuationMode_);
    scheduleUiRefresh();
}

bool AppController::effectiveChinesePunctuation() const {
    switch (punctuationMode_) {
    case PunctuationMode::FollowLanguage:
        return chineseMode_;
    case PunctuationMode::Chinese:
        return true;
    case PunctuationMode::English:
        return false;
    }
    return false;
}

void AppController::refreshMatches() {
    currentMatches_ =
        ranking_.rankComposition(rawInput_, userPhrases_,
                                 inputRules_, inputRoutes_,
                                 QDateTime::currentMSecsSinceEpoch(),
                                 phraseCompletionEnabled_);
    page_ = 0;
    selectedIndex_ = 0;
}

void AppController::refreshSuffixSuggestions(
    const QString& baseText, std::uintptr_t targetWindow,
    bool refreshImmediately) {
    suffixSuggestions_.clear();
    suffixBaseText_.clear();
    suffixTargetWindow_ = 0;
    suffixSelectedIndex_ = -1;

    const auto cleanBase = baseText.trimmed();
    if (!active_ ||
        (!suffixSuggestionsEnabled_ &&
         !continuationSuggestionsEnabled_) ||
        cleanBase.isEmpty() || targetWindow == 0 ||
        !rawInput_.isEmpty()) {
        suffixTransitionPending_ = false;
        candidateWindow_.hideCandidate();
        return;
    }

    const auto foreground =
        reinterpret_cast<std::uintptr_t>(GetForegroundWindow());
    if (foreground != targetWindow) {
        breakContinuationChain();
        suffixTransitionPending_ = false;
        candidateWindow_.hideCandidate();
        return;
    }

    const auto nowMs = QDateTime::currentMSecsSinceEpoch();
    if (!lastConfirmedWord_.isEmpty() &&
        nowMs - lastConfirmedWordAtMs_ >=
            kContinuationChainTimeoutMs) {
        breakContinuationChain();
    }

    const qint64 selectionSequence = inputRoutes_.selectionSequence();
    QVector<SuffixSuggestion> suggestions;
    QSet<QString> displayedTexts;

    const bool continuationIsCurrent =
        continuationSuggestionsEnabled_ &&
        !lastConfirmedWord_.isEmpty() &&
        cleanBase == lastConfirmedWord_ &&
        targetWindow == lastConfirmedWordWindow_ &&
        nowMs - lastConfirmedWordAtMs_ <
            kContinuationChainTimeoutMs;
    if (continuationIsCurrent) {
        auto continuations = ranking_.rankContinuationSuggestions(
            cleanBase, continuations_, selectionSequence);
        suggestions.reserve(continuations.size());
        for (auto& suggestion : continuations) {
            displayedTexts.insert(suggestion.suffix);
            suggestions.append(std::move(suggestion));
        }
    }

    if (suffixSuggestionsEnabled_ &&
        cleanBase.toUcs4().size() >= 2) {
        auto suffixes = ranking_.rankSuffixSuggestions(
            cleanBase, userPhrases_, selectionSequence);
        for (auto& suggestion : suffixes) {
            if (displayedTexts.contains(suggestion.suffix)) {
                continue;
            }
            displayedTexts.insert(suggestion.suffix);
            suggestions.append(std::move(suggestion));
        }
    }

    if (suggestions.isEmpty()) {
        suffixTransitionPending_ = false;
        candidateWindow_.hideCandidate();
        return;
    }

    suffixTransitionPending_ = false;
    suffixSuggestions_ = std::move(suggestions);
    suffixBaseText_ = cleanBase;
    suffixTargetWindow_ = targetWindow;
    suffixPage_ = 0;
    suffixSelectedIndex_ = 0;
    if (refreshImmediately) {
        refreshCandidateWindow();
    } else {
        scheduleUiRefresh();
    }
}

void AppController::clearSuffixSuggestions(bool hideCandidate) {
    suffixSuggestions_.clear();
    suffixBaseText_.clear();
    suffixTargetWindow_ = 0;
    suffixPage_ = 0;
    suffixSelectedIndex_ = -1;
    if (hideCandidate) {
        suffixTransitionPending_ = false;
        candidateWindow_.hideCandidate();
    }
}

void AppController::removeContinuationSuggestions() {
    if (suffixSuggestions_.isEmpty()) {
        return;
    }

    suffixSuggestions_.erase(
        std::remove_if(
            suffixSuggestions_.begin(), suffixSuggestions_.end(),
            [](const auto& suggestion) {
                return suggestion.kind == SuggestionKind::Continuation;
            }),
        suffixSuggestions_.end());
    if (suffixSuggestions_.isEmpty()) {
        clearSuffixSuggestions();
        return;
    }

    const int pageCount =
        std::max(1, static_cast<int>(std::ceil(
                        static_cast<double>(suffixSuggestions_.size()) /
                        kSuffixPageSize)));
    suffixPage_ = std::clamp(
        suffixPage_, 0, pageCount - 1);
    suffixSelectedIndex_ = std::clamp(
        suffixSelectedIndex_, suffixPage_ * kSuffixPageSize,
        std::min(
            static_cast<int>(suffixSuggestions_.size()) - 1,
            suffixPage_ * kSuffixPageSize + kSuffixPageSize - 1));
    scheduleUiRefresh();
}

void AppController::scheduleUiRefresh() {
    if (uiRefreshPending_) {
        return;
    }
    uiRefreshPending_ = true;
    QTimer::singleShot(0, this, [this] {
        uiRefreshPending_ = false;
        refreshCandidateWindow();
    });
}

void AppController::refreshCandidateWindow() {
    if (!active_) {
        suffixTransitionPending_ = false;
        clearSuffixSuggestions();
        candidateWindow_.hideCandidate();
        return;
    }

    if (!suffixSuggestions_.isEmpty()) {
        const auto foreground =
            reinterpret_cast<std::uintptr_t>(GetForegroundWindow());
        if (foreground != suffixTargetWindow_) {
            breakContinuationChain();
            clearSuffixSuggestions();
            return;
        }
        if (!lastConfirmedWord_.isEmpty() &&
            QDateTime::currentMSecsSinceEpoch() -
                    lastConfirmedWordAtMs_ >=
                kContinuationChainTimeoutMs) {
            breakContinuationChain();
            removeContinuationSuggestions();
            if (suffixSuggestions_.isEmpty()) {
                return;
            }
        }

        const auto anchor =
            lastCaretAnchor_.value_or(CaretLocator::fallbackNearCursor());
        const int suffixCount =
            static_cast<int>(suffixSuggestions_.size());
        const int suffixPageCount =
            std::max(1, static_cast<int>(std::ceil(
                            static_cast<double>(suffixCount) /
                            kSuffixPageSize)));
        suffixPage_ = std::clamp(
            suffixPage_, 0, suffixPageCount - 1);
        const int suffixStart = suffixPage_ * kSuffixPageSize;
        const int suffixEnd =
            std::min(suffixCount, suffixStart + kSuffixPageSize);
        const auto pageSuggestions =
            suffixSuggestions_.mid(
                suffixStart,
                std::max(0, suffixEnd - suffixStart));
        const int selectedWithinPage =
            std::clamp(
                suffixSelectedIndex_ - suffixStart, 0,
                std::max(0,
                         static_cast<int>(
                             pageSuggestions.size()) -
                             1));
        candidateWindow_.showSuffixSuggestions(
            suffixBaseText_, pageSuggestions, selectedWithinPage,
            suffixPage_, suffixPageCount, anchor);
        return;
    }

    if (rawInput_.isEmpty()) {
        if (suffixTransitionPending_) {
            return;
        }
        candidateWindow_.hideCandidate();
        return;
    }

    const int pageCount =
        std::max(1, static_cast<int>(std::ceil(
                        static_cast<double>(currentMatches_.size()) / kPageSize)));
    page_ = std::clamp(page_, 0, pageCount - 1);
    const int start = page_ * kPageSize;
    const int matchCount = static_cast<int>(currentMatches_.size());
    const int end = std::min(matchCount, start + kPageSize);
    const auto pageCandidates =
        currentMatches_.mid(start, std::max(0, end - start));
    const int selectedWithinPage =
        std::clamp(selectedIndex_ - start, 0,
                   std::max(0, static_cast<int>(pageCandidates.size()) - 1));

    QVector<int> syllableBoundaryOffsets;
    int segmentationCutoff = -1;
    if (selectedIndex_ >= 0 &&
        selectedIndex_ < static_cast<int>(currentMatches_.size())) {
        const auto& selectedCandidate = currentMatches_.at(selectedIndex_);
        segmentationCutoff = selectedCandidate.consumedRawLength;
        syllableBoundaryOffsets =
            RankingEngine::syllableBoundaryOffsets(
                selectedCandidate.definition.pinyin, rawInput_,
                segmentationCutoff, inputRules_);
    }

    QPoint anchor;
    if (const auto located =
            CaretLocator::locateForWindow(composeTargetWindow_)) {
        lastCaretAnchor_ = *located;
        anchor = *located;
    } else if (lastCaretAnchor_.has_value()) {
        anchor = *lastCaretAnchor_;
    } else {
        anchor = CaretLocator::fallbackNearCursor();
    }

    candidateWindow_.showCandidates(
        sessionText_, rawInput_, compositionCursor_, syllableBoundaryOffsets,
        segmentationCutoff, pageCandidates, selectedWithinPage,
        page_, pageCount, chineseMode_, anchor);
}

void AppController::commitCurrentCandidate(
    const QString& completionSuffix) {
    clearSuffixSuggestions(false);
    if (currentMatches_.isEmpty() || selectedIndex_ < 0 ||
        selectedIndex_ >= currentMatches_.size()) {
        clearComposition();
        scheduleUiRefresh();
        return;
    }

    const auto candidate = currentMatches_.at(selectedIndex_);
    const auto text = candidate.definition.text;
    const auto pinyin = candidate.definition.pinyin;
    const auto targetWindow = composeTargetWindow_;
    const auto foreground =
        reinterpret_cast<std::uintptr_t>(GetForegroundWindow());
    if (targetWindow != 0 && foreground != targetWindow) {
        trayController_.showMessage(
            QStringLiteral("目标窗口已切换"),
            QStringLiteral("为避免把文字发到错误位置，本次候选没有上屏。"));
        breakContinuationChain();
        clearComposition();
        scheduleUiRefresh();
        return;
    }

    const auto selectedAtMs = QDateTime::currentMSecsSinceEpoch();
    const auto selectionSequence =
        inputRoutes_.advanceSelectionSequence();
    const int consumedLength =
        std::clamp(candidate.consumedRawLength, 1,
                   static_cast<int>(rawInput_.size()));
    const auto consumedRaw = rawInput_.left(consumedLength);
    if (candidate.kind == CandidateKind::Character) {
        preferences_.recordSelection(
            text, pinyin, selectedAtMs, selectionSequence);
        scheduleLearningDataSave(LearningDataKind::Preferences);
        settingsWindow_.refreshCandidateStats(text, pinyin);
    } else {
        userPhrases_.recordCandidateSelection(
            text, pinyin, selectedAtMs, selectionSequence);
        scheduleLearningDataSave(LearningDataKind::UserPhrases);
        settingsWindow_.refreshPhrases();
    }

    inputRoutes_.recordSelection(
        text, pinyin, rawInput_, selectedAtMs, selectionSequence);
    scheduleLearningDataSave(LearningDataKind::InputRoutes);

    sessionText_.append(text);
    sessionTextParts_.append(text);
    sessionPinyinParts_.append(pinyin);
    sessionCandidateKinds_.append(candidate.kind);

    sessionConsumedParts_.append(consumedRaw);
    rawInput_.remove(0, consumedLength);
    compositionCursor_ =
        std::clamp(compositionCursor_ - consumedLength, 0,
                   static_cast<int>(rawInput_.size()));

    if (rawInput_.isEmpty() || !completionSuffix.isEmpty()) {
        finishStagedComposition(completionSuffix);
    } else {
        refreshMatches();
        scheduleUiRefresh();
    }
}

void AppController::finishStagedComposition(
    const QString& completionSuffix) {
    const auto completionText = sessionText_;
    const auto completionPinyin =
        sessionPinyinParts_.join(QLatin1Char('\''));
    const bool countCompletedPhraseSelection =
        sessionCandidateKinds_.size() != 1 ||
        sessionCandidateKinds_.first() != CandidateKind::UserPhrase;
    const auto targetWindow = composeTargetWindow_;
    const auto completedAtMs = QDateTime::currentMSecsSinceEpoch();
    const auto selectionSequence = inputRoutes_.selectionSequence();
    const bool finishingForSuffix =
        rawInput_.isEmpty() && completionSuffix.isEmpty() &&
        (suffixSuggestionsEnabled_ || continuationSuggestionsEnabled_);
    suffixTransitionPending_ = finishingForSuffix;
    clearComposition();
    if (completionText.isEmpty()) {
        suffixTransitionPending_ = false;
        scheduleUiRefresh();
        return;
    }

    QTimer::singleShot(
        0, this,
        [this, targetWindow, completionText, completionPinyin,
         completionSuffix, completedAtMs, selectionSequence,
         countCompletedPhraseSelection] {
        const auto foreground =
            reinterpret_cast<std::uintptr_t>(GetForegroundWindow());
        if (targetWindow != 0 && foreground != targetWindow) {
            trayController_.showMessage(
                QStringLiteral("目标窗口已切换"),
                QStringLiteral("为避免把文字发到错误位置，本次候选没有上屏。"));
            breakContinuationChain();
            suffixTransitionPending_ = false;
            candidateWindow_.hideCandidate();
            return;
        }

        const bool sent =
            TextInjector::sendText(completionText + completionSuffix);
        if (!sent) {
            trayController_.showMessage(
                QStringLiteral("无法写入目标窗口"),
                QStringLiteral("目标程序可能以更高权限运行，或拒绝了模拟键盘输入。"));
            breakContinuationChain();
            suffixTransitionPending_ = false;
            candidateWindow_.hideCandidate();
            return;
        }

        recordCompletedSession(
            completionText, completionPinyin, completedAtMs,
            selectionSequence, countCompletedPhraseSelection);
        recordConfirmedWord(
            completionText, targetWindow, completedAtMs,
            selectionSequence);
        if (completionSuffix.isEmpty()) {
            refreshSuffixSuggestions(
                completionText, targetWindow, true);
        } else {
            breakContinuationChain();
            suffixTransitionPending_ = false;
            candidateWindow_.hideCandidate();
        }
    });
}

bool AppController::commitSuffixSuggestion(int index) {
    if (index < 0 ||
        index >= static_cast<int>(suffixSuggestions_.size())) {
        clearSuffixSuggestions();
        scheduleUiRefresh();
        return false;
    }

    const auto suggestion = suffixSuggestions_.at(index);
    const auto targetWindow = suffixTargetWindow_;
    const auto foreground =
        reinterpret_cast<std::uintptr_t>(GetForegroundWindow());
    const bool sourceEnabled =
        suggestion.kind == SuggestionKind::Continuation
            ? continuationSuggestionsEnabled_
            : suffixSuggestionsEnabled_;
    if (!active_ || !sourceEnabled ||
        targetWindow == 0 || foreground != targetWindow) {
        breakContinuationChain();
        clearSuffixSuggestions();
        scheduleUiRefresh();
        return false;
    }

    if (suggestion.kind == SuggestionKind::Continuation) {
        const auto nowMs = QDateTime::currentMSecsSinceEpoch();
        const bool chainIsCurrent =
            !lastConfirmedWord_.isEmpty() &&
            suggestion.fromText == lastConfirmedWord_ &&
            targetWindow == lastConfirmedWordWindow_ &&
            nowMs - lastConfirmedWordAtMs_ <
                kContinuationChainTimeoutMs;
        if (!chainIsCurrent) {
            breakContinuationChain();
            clearSuffixSuggestions();
            scheduleUiRefresh();
            return false;
        }
    }

    if (!TextInjector::sendText(suggestion.suffix)) {
        trayController_.showMessage(
            QStringLiteral("无法写入后缀"),
            QStringLiteral("目标程序可能以更高权限运行，或拒绝了模拟键盘输入。"));
        breakContinuationChain();
        clearSuffixSuggestions();
        scheduleUiRefresh();
        return false;
    }

    const auto selectedAtMs = QDateTime::currentMSecsSinceEpoch();
    const auto selectionSequence =
        inputRoutes_.advanceSelectionSequence();

    if (suggestion.kind == SuggestionKind::Continuation) {
        continuations_.recordSelection(
            suggestion.fromText, suggestion.suffix, selectedAtMs,
            selectionSequence);
        scheduleLearningDataSave(LearningDataKind::Continuations);
        settingsWindow_.refreshContinuations();

        lastConfirmedWord_ = suggestion.suffix;
        lastConfirmedWordWindow_ = targetWindow;
        lastConfirmedWordAtMs_ = selectedAtMs;
        continuationChainTimer_.start(kContinuationChainTimeoutMs);
        clearSuffixSuggestions(false);
        refreshSuffixSuggestions(
            suggestion.suffix, targetWindow, true);
        return true;
    }

    userPhrases_.recordCandidateSelection(
        suggestion.phraseText, suggestion.pinyin, selectedAtMs,
        selectionSequence);
    scheduleLearningDataSave(LearningDataKind::UserPhrases);
    settingsWindow_.refreshPhrases();
    const auto nextBaseText = suggestion.suffix;
    recordConfirmedWord(
        nextBaseText, targetWindow, selectedAtMs, selectionSequence);
    clearSuffixSuggestions(false);
    refreshSuffixSuggestions(nextBaseText, targetWindow, true);
    return true;
}

bool AppController::undoLastStagedSelection() {
    if (sessionTextParts_.isEmpty() || sessionPinyinParts_.isEmpty() ||
        sessionConsumedParts_.isEmpty()) {
        return false;
    }

    sessionTextParts_.removeLast();
    sessionPinyinParts_.removeLast();
    sessionCandidateKinds_.removeLast();
    const auto restoredRaw = sessionConsumedParts_.takeLast();
    sessionText_ = sessionTextParts_.join(QString());

    rawInput_.prepend(restoredRaw);
    compositionCursor_ =
        std::clamp(compositionCursor_ + static_cast<int>(restoredRaw.size()), 0,
                   static_cast<int>(rawInput_.size()));
    return true;
}

void AppController::recordCompletedSession(const QString& text,
                                           const QString& pinyin,
                                           qint64 completedAtMs,
                                           qint64 selectionSequence,
                                           bool countSelection) {
    if (text.toUcs4().size() < 2) {
        return;
    }

    userPhrases_.recordCompletedInput(
        text, pinyin, completedAtMs, selectionSequence, countSelection);
    scheduleLearningDataSave(LearningDataKind::UserPhrases);
    settingsWindow_.refreshPhrases();
}

void AppController::recordConfirmedWord(const QString& text,
                                        std::uintptr_t targetWindow,
                                        qint64 confirmedAtMs,
                                        qint64 selectionSequence) {
    Q_UNUSED(selectionSequence)

    const auto cleanText = text.trimmed();
    if (cleanText.isEmpty()) {
        return;
    }
    if (!continuationSuggestionsEnabled_ || targetWindow == 0) {
        breakContinuationChain();
        return;
    }

    const bool followsPreviousWord =
        !lastConfirmedWord_.isEmpty() &&
        lastConfirmedWordWindow_ == targetWindow &&
        confirmedAtMs >= lastConfirmedWordAtMs_ &&
        confirmedAtMs - lastConfirmedWordAtMs_ <
            kContinuationChainTimeoutMs;
    if (followsPreviousWord) {
        continuations_.recordCooccurrence(
            lastConfirmedWord_, cleanText, confirmedAtMs);
        scheduleLearningDataSave(LearningDataKind::Continuations);
        settingsWindow_.refreshContinuations();
    }

    lastConfirmedWord_ = cleanText;
    lastConfirmedWordWindow_ = targetWindow;
    lastConfirmedWordAtMs_ = confirmedAtMs;
    continuationChainTimer_.start(kContinuationChainTimeoutMs);
}

void AppController::scheduleLearningDataSave(LearningDataKind kind) {
    if (shuttingDown_) {
        return;
    }

    switch (kind) {
    case LearningDataKind::Preferences:
        preferencesSavePending_ = true;
        break;
    case LearningDataKind::UserPhrases:
        userPhrasesSavePending_ = true;
        break;
    case LearningDataKind::InputRoutes:
        inputRoutesSavePending_ = true;
        break;
    case LearningDataKind::Continuations:
        continuationsSavePending_ = true;
        break;
    }

    if (initialized_) {
        learningSaveTimer_.start(kLearningSaveDelayMs);
    }
}

void AppController::saveScheduledLearningData() {
    if (!initialized_ || shuttingDown_) {
        return;
    }

    QStringList failedStores;
    if (preferencesSavePending_) {
        preferencesSavePending_ = false;
        if (!preferences_.save()) {
            failedStores.append(QStringLiteral("单字学习记录"));
        }
    }
    if (userPhrasesSavePending_) {
        userPhrasesSavePending_ = false;
        if (!userPhrases_.save()) {
            failedStores.append(QStringLiteral("用户词组"));
        }
    }
    if (inputRoutesSavePending_) {
        inputRoutesSavePending_ = false;
        if (!inputRoutes_.save()) {
            failedStores.append(QStringLiteral("输入路径记录"));
        }
    }
    if (continuationsSavePending_) {
        continuationsSavePending_ = false;
        if (!continuations_.save()) {
            failedStores.append(QStringLiteral("连续词记录"));
        }
    }

    if (!failedStores.isEmpty()) {
        trayController_.showMessage(
            QStringLiteral("学习记录保存失败"),
            QStringLiteral("%1 未能写入磁盘。")
                .arg(failedStores.join(QStringLiteral("、"))));
    }
}

void AppController::breakContinuationChain() {
    continuationChainTimer_.stop();
    lastConfirmedWord_.clear();
    lastConfirmedWordWindow_ = 0;
    lastConfirmedWordAtMs_ = 0;
}

void AppController::clearComposition() {
    rawInput_.clear();
    sessionText_.clear();
    sessionTextParts_.clear();
    sessionPinyinParts_.clear();
    sessionConsumedParts_.clear();
    sessionCandidateKinds_.clear();
    currentMatches_.clear();
    compositionCursor_ = 0;
    selectedIndex_ = 0;
    page_ = 0;
    composeTargetWindow_ = 0;
}

void AppController::applyExternalState() {
    if (!initialized_) {
        return;
    }
    settingsWindow_.setActive(active_);
    settingsWindow_.setInputMode(chineseMode_);
    settingsWindow_.setPunctuationMode(punctuationMode_);
    trayController_.setActive(active_);
    trayController_.setInputMode(chineseMode_);
    trayController_.setPunctuationMode(punctuationMode_);
    inputToolbarWindow_.setState(
        active_, chineseMode_, punctuationMode_);
    if (!active_) {
        breakContinuationChain();
        clearSuffixSuggestions();
        candidateWindow_.hideCandidate();
    }
}

void AppController::reloadDictionary() {
    if (!repository_.reload()) {
        QMessageBox::warning(&settingsWindow_, QStringLiteral("重新加载失败"),
                             repository_.lastError());
        return;
    }
    if (!userPhrases_.reload()) {
        QMessageBox::warning(&settingsWindow_, QStringLiteral("重新加载用户词组失败"),
                             userPhrases_.lastError());
    }
    if (!inputRules_.reload()) {
        QMessageBox::warning(&settingsWindow_, QStringLiteral("重新加载输入规则失败"),
                             inputRules_.lastError());
    }
    if (!inputRoutes_.reload()) {
        QMessageBox::warning(
            &settingsWindow_, QStringLiteral("重新加载输入路径失败"),
            inputRoutes_.lastError());
    }
    if (!continuations_.reload()) {
        QMessageBox::warning(
            &settingsWindow_, QStringLiteral("重新加载连续词记录失败"),
            continuations_.lastError());
    }
    breakContinuationChain();
    settingsWindow_.refreshTable();
    if (!suffixSuggestions_.isEmpty()) {
        refreshSuffixSuggestions(suffixBaseText_, suffixTargetWindow_);
    }
    if (!rawInput_.isEmpty()) {
        refreshMatches();
        scheduleUiRefresh();
    }
}

void AppController::saveDictionary() {
    if (!repository_.save(repository_.path())) {
        QMessageBox::warning(&settingsWindow_, QStringLiteral("词库保存失败"),
                             QStringLiteral("无法写入词库文件。"));
    }
    if (!rawInput_.isEmpty()) {
        refreshMatches();
        scheduleUiRefresh();
    }
}

void AppController::saveUserPhrases() {
    if (!userPhrases_.save()) {
        QMessageBox::warning(&settingsWindow_, QStringLiteral("用户词组保存失败"),
                             userPhrases_.lastError());
    }
    if (!suffixSuggestions_.isEmpty()) {
        refreshSuffixSuggestions(suffixBaseText_, suffixTargetWindow_);
    }
    if (!rawInput_.isEmpty()) {
        refreshMatches();
        scheduleUiRefresh();
    }
}

void AppController::saveInputRules() {
    if (!inputRules_.save()) {
        QMessageBox::warning(&settingsWindow_, QStringLiteral("输入改写规则保存失败"),
                             inputRules_.lastError());
    }
    if (!rawInput_.isEmpty()) {
        refreshMatches();
        scheduleUiRefresh();
    }
}

void AppController::saveUsageStats() {
    if (!preferences_.save()) {
        QMessageBox::warning(
            &settingsWindow_, QStringLiteral("学习记录保存失败"),
            preferences_.lastError());
    }
    if (!userPhrases_.save()) {
        QMessageBox::warning(
            &settingsWindow_, QStringLiteral("用户词组保存失败"),
            userPhrases_.lastError());
    }
    if (!inputRoutes_.save()) {
        QMessageBox::warning(
            &settingsWindow_, QStringLiteral("输入路径记录保存失败"),
            inputRoutes_.lastError());
    }
    if (!suffixSuggestions_.isEmpty()) {
        refreshSuffixSuggestions(suffixBaseText_, suffixTargetWindow_);
    }
    if (!rawInput_.isEmpty()) {
        refreshMatches();
        scheduleUiRefresh();
    }
}

void AppController::saveContinuations() {
    if (!continuations_.save()) {
        QMessageBox::warning(
            &settingsWindow_, QStringLiteral("连锁续写保存失败"),
            continuations_.lastError());
    }

    settingsWindow_.refreshContinuations();
    removeContinuationSuggestions();
    if (!rawInput_.isEmpty()) {
        refreshMatches();
        scheduleUiRefresh();
    } else if (!lastConfirmedWord_.isEmpty()) {
        refreshSuffixSuggestions(
            lastConfirmedWord_, lastConfirmedWordWindow_);
    }
}

void AppController::openDataDirectory() {
    QDesktopServices::openUrl(QUrl::fromLocalFile(dataDirectory()));
}

void AppController::shutdown() {
    if (shuttingDown_) {
        return;
    }
    shuttingDown_ = true;
    learningSaveTimer_.stop();
    breakContinuationChain();
    keyboardCapture_.stop();
    mouseCapture_.stop();
    if (initialized_) {
        preferences_.save();
        userPhrases_.save();
        inputRules_.save();
        inputRoutes_.save();
        continuations_.save();
    }
}

QString AppController::dataDirectory() const {
    return QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("data"));
}

}  // namespace private_ime

