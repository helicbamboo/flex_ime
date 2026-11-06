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
#include <QTimer>
#include <QUrl>

#include <windows.h>

#include <algorithm>
#include <cmath>

namespace private_ime {

namespace {

constexpr int kPageSize = 8;
constexpr int kMaxRawLength = 64;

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
    case VK_OEM_7:
        return stroke.shiftDown ? QStringLiteral("“") : QStringLiteral("‘");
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
      trayController_(this) {}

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

    const auto rulePath = QDir(dataPath).filePath(QStringLiteral("input-rules.json"));
    if (!inputRules_.load(rulePath)) {
        QMessageBox::warning(
            nullptr, QStringLiteral("输入改写规则损坏"),
            QStringLiteral("无法读取输入改写规则，将使用空规则继续运行：%1")
                .arg(inputRules_.lastError()));
    }

    candidateWindow_.hide();
    settingsWindow_.setDataSources(&repository_, &preferences_, &userPhrases_,
                                   &inputRules_);
    settingsWindow_.setWindowIcon(TrayController::applicationIcon());
    settingsWindow_.setActive(false);
    settingsWindow_.setInputMode(chineseMode_);
    settingsWindow_.setPunctuationMode(punctuationMode_);

    connect(&settingsWindow_, &SettingsWindow::activeToggleRequested,
            this, &AppController::setActive);
    connect(&settingsWindow_, &SettingsWindow::dictionaryEdited,
            this, &AppController::saveDictionary);
    connect(&settingsWindow_, &SettingsWindow::phrasesEdited,
            this, &AppController::saveUserPhrases);
    connect(&settingsWindow_, &SettingsWindow::rulesEdited,
            this, &AppController::saveInputRules);
    connect(&settingsWindow_, &SettingsWindow::reloadRequested,
            this, &AppController::reloadDictionary);
    connect(&settingsWindow_, &SettingsWindow::openDataRequested,
            this, &AppController::openDataDirectory);
    connect(&settingsWindow_, &SettingsWindow::quitRequested,
            qApp, &QCoreApplication::quit);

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
    clearComposition();
    scheduleUiRefresh();
    QTimer::singleShot(0, this, &AppController::applyExternalState);
}

void AppController::showSettings() {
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
    SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    SetForegroundWindow(window);
    QTimer::singleShot(150, this, [this] {
        if (!settingsWindow_.isVisible()) {
            return;
        }
        const auto currentWindow =
            reinterpret_cast<HWND>(settingsWindow_.winId());
        if (GetForegroundWindow() == currentWindow) {
            SetWindowPos(currentWindow, HWND_NOTOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
    });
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

    const auto punctuation =
        effectiveChinesePunctuation() ? chinesePunctuationFor(stroke)
                                      : QString();
    if (!punctuation.isEmpty()) {
        if (rawInput_.isEmpty()) {
            if (!TextInjector::sendText(punctuation)) {
                trayController_.showMessage(
                    QStringLiteral("无法写入标点"),
                    QStringLiteral("目标程序拒绝了模拟键盘输入。"));
            }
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
            std::min(compositionCursor_, static_cast<int>(rawInput_.size())) - 1;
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
            clearComposition();
        } else {
            refreshMatches();
        }
        scheduleUiRefresh();
        return true;
    }

    if (stroke.virtualKey == VK_ESCAPE) {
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
    if (isNumberKey(stroke.virtualKey)) {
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

void AppController::setChineseMode(bool chineseMode) {
    if (chineseMode_ == chineseMode) {
        return;
    }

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
                                 QDateTime::currentMSecsSinceEpoch());
    page_ = 0;
    selectedIndex_ = 0;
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
    if (!active_ || rawInput_.isEmpty()) {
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

    candidateWindow_.showCandidates(
        sessionText_, rawInput_, compositionCursor_, syllableBoundaryOffsets,
        segmentationCutoff, pageCandidates, selectedWithinPage,
        page_, pageCount, chineseMode_,
        CaretLocator::locateNearCaret());
}

void AppController::commitCurrentCandidate(
    const QString& completionSuffix) {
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
        clearComposition();
        scheduleUiRefresh();
        return;
    }

    const auto selectedAtMs = QDateTime::currentMSecsSinceEpoch();
    const int consumedLength =
        std::clamp(candidate.consumedRawLength, 1,
                   static_cast<int>(rawInput_.size()));
    const auto consumedRaw = rawInput_.left(consumedLength);
    if (candidate.kind == CandidateKind::Character) {
        preferences_.recordSelection(text, selectedAtMs);
        if (!preferences_.save()) {
            trayController_.showMessage(
                QStringLiteral("学习记录保存失败"),
                QStringLiteral("候选仍会上屏，但本次单字选择没有写入磁盘。"));
        }
        settingsWindow_.refreshCandidateStats(text);
    } else {
        userPhrases_.recordCandidateSelection(text, pinyin, selectedAtMs);
        if (!userPhrases_.save()) {
            trayController_.showMessage(
                QStringLiteral("用户词组保存失败"),
                QStringLiteral("候选仍会上屏，但本次词组选择没有写入磁盘。"));
        }
        settingsWindow_.refreshPhrases();
    }

    inputRoutes_.recordSelection(text, pinyin, rawInput_, selectedAtMs);
    if (!inputRoutes_.save()) {
        trayController_.showMessage(
            QStringLiteral("输入路径保存失败"),
            QStringLiteral("候选仍会上屏，但本次输入路径没有写入磁盘。"));
    }

    sessionText_.append(text);
    sessionTextParts_.append(text);
    sessionPinyinParts_.append(pinyin);
    sessionCandidateKinds_.append(candidate.kind);

    sessionConsumedParts_.append(consumedRaw);
    rawInput_.remove(0, consumedLength);
    compositionCursor_ =
        std::clamp(compositionCursor_ - consumedLength, 0,
                   static_cast<int>(rawInput_.size()));

    QString completionText;
    QString completionPinyin;
    bool countCompletedPhraseSelection = true;
    if (rawInput_.isEmpty() || !completionSuffix.isEmpty()) {
        completionText = sessionText_;
        completionPinyin = sessionPinyinParts_.join(QLatin1Char('\''));
        countCompletedPhraseSelection =
            sessionCandidateKinds_.size() != 1 ||
            sessionCandidateKinds_.first() != CandidateKind::UserPhrase;
        clearComposition();
    } else {
        refreshMatches();
    }
    scheduleUiRefresh();

    if (completionText.isEmpty()) {
        return;
    }

    QTimer::singleShot(
        0, this,
        [this, targetWindow, completionText, completionPinyin,
         completionSuffix, selectedAtMs,
         countCompletedPhraseSelection] {
        const auto foreground =
            reinterpret_cast<std::uintptr_t>(GetForegroundWindow());
        if (targetWindow != 0 && foreground != targetWindow) {
            trayController_.showMessage(
                QStringLiteral("目标窗口已切换"),
                QStringLiteral("为避免把文字发到错误位置，本次候选没有上屏。"));
            return;
        }

        if (!TextInjector::sendText(completionText + completionSuffix)) {
            trayController_.showMessage(
                QStringLiteral("无法写入目标窗口"),
                QStringLiteral("目标程序可能以更高权限运行，或拒绝了模拟键盘输入。"));
            return;
        }
        recordCompletedSession(
            completionText, completionPinyin, selectedAtMs,
            countCompletedPhraseSelection);
    });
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
                                           bool countSelection) {
    if (text.toUcs4().size() < 2) {
        return;
    }

    userPhrases_.recordCompletedInput(
        text, pinyin, completedAtMs, countSelection);
    if (!userPhrases_.save()) {
        trayController_.showMessage(
            QStringLiteral("用户词组保存失败"),
            QStringLiteral("本次输入已经上屏，但新词组没有写入磁盘。"));
    }
    settingsWindow_.refreshPhrases();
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

void AppController::openDataDirectory() {
    QDesktopServices::openUrl(QUrl::fromLocalFile(dataDirectory()));
}

void AppController::shutdown() {
    if (shuttingDown_) {
        return;
    }
    shuttingDown_ = true;
    keyboardCapture_.stop();
    if (initialized_) {
        preferences_.save();
        userPhrases_.save();
        inputRules_.save();
        inputRoutes_.save();
    }
}

QString AppController::dataDirectory() const {
    return QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("data"));
}

}  // namespace private_ime

