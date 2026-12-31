#include "ui/DisplayStability.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEvent>
#include <QGuiApplication>
#include <QScreen>
#include <QVariant>
#include <QWidget>
#include <QWindow>

#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

namespace private_ime {

namespace {

constexpr char kStableDpiScaleProperty[] =
    "flexImeStableDpiScale";
constexpr char kPendingDpiScaleProperty[] =
    "flexImePendingDpiScale";
constexpr char kPendingDpiSinceProperty[] =
    "flexImePendingDpiSince";
constexpr qreal kDpiScaleTolerance = 0.02;
constexpr qint64 kDpiChangeConfirmationMs = 1200;
constexpr qint64 kDisplayChangeSettleMs = 3000;
constexpr qint64 kResumeSettleMs = 12000;
constexpr std::array<int, 10> kRefreshDelaysMs{
    40, 90, 160, 280, 450, 700, 1100, 1700, 2600, 4000,
};

QElapsedTimer& displayClock() {
    static QElapsedTimer timer;
    if (!timer.isValid()) {
        timer.start();
    }
    return timer;
}

qint64 gDisplaySettleUntilMs = 0;

void markDisplayEnvironmentSettling(qint64 durationMs) {
    const qint64 until = displayClock().elapsed() + durationMs;
    gDisplaySettleUntilMs = std::max(gDisplaySettleUntilMs, until);
}

qreal validDpiScale(qreal scale) {
    if (!std::isfinite(scale) || scale < 0.5 || scale > 4.0) {
        return 0.0;
    }
    return scale;
}

void appendDpiScale(std::vector<qreal>& scales, qreal scale) {
    scale = validDpiScale(scale);
    if (scale <= 0.0) {
        return;
    }
    const auto duplicate = std::find_if(
        scales.cbegin(), scales.cend(), [scale](qreal existing) {
            return std::abs(existing - scale) < 0.01;
        });
    if (duplicate == scales.cend()) {
        scales.push_back(scale);
    }
}

QScreen* screenForWindow(QWidget* window) {
    if (window == nullptr) {
        return nullptr;
    }

    if (auto* screen = window->screen(); screen != nullptr) {
        return screen;
    }

    const auto frame = window->frameGeometry();
    if (auto* screen = QGuiApplication::screenAt(frame.center());
        screen != nullptr) {
        return screen;
    }
    if (auto* screen = QGuiApplication::screenAt(window->pos());
        screen != nullptr) {
        return screen;
    }
    return QGuiApplication::primaryScreen();
}

std::vector<qreal> currentWindowDpiScales(QWidget* window) {
    std::vector<qreal> scales;
    if (window == nullptr) {
        return scales;
    }

    const auto nativeWindow = reinterpret_cast<HWND>(window->winId());
    if (nativeWindow != nullptr) {
        const UINT dpi = GetDpiForWindow(nativeWindow);
        if (dpi > 0) {
            appendDpiScale(scales, static_cast<qreal>(dpi) / 96.0);
        }
    }

    appendDpiScale(scales, window->devicePixelRatioF());
    if (auto* screen = screenForWindow(window); screen != nullptr) {
        appendDpiScale(scales, screen->devicePixelRatio());
        appendDpiScale(scales, screen->logicalDotsPerInch() / 96.0);
    }
    return scales;
}

qreal strongestCurrentDpiScale(QWidget* window) {
    const auto scales = currentWindowDpiScales(window);
    if (scales.empty()) {
        return window != nullptr
                   ? validDpiScale(window->devicePixelRatioF())
                   : 0.0;
    }
    return *std::max_element(scales.cbegin(), scales.cend());
}

void clearPendingDpiScale(QWidget* window) {
    if (window == nullptr) {
        return;
    }
    window->setProperty(kPendingDpiScaleProperty, QVariant());
    window->setProperty(kPendingDpiSinceProperty, QVariant());
}

qreal stableWindowDpiScale(QWidget* window) {
    if (window == nullptr) {
        return 1.0;
    }

    const auto scales = currentWindowDpiScales(window);
    const qreal previous = validDpiScale(
        window->property(kStableDpiScaleProperty).toDouble());
    if (previous > 0.0) {
        const bool previousStillPresent = std::any_of(
            scales.cbegin(), scales.cend(), [previous](qreal scale) {
                return std::abs(scale - previous) < kDpiScaleTolerance;
            });
        if (previousStillPresent) {
            clearPendingDpiScale(window);
            return previous;
        }
        if (displayEnvironmentIsSettling()) {
            return previous;
        }

        const qreal target =
            scales.empty()
                ? strongestCurrentDpiScale(window)
                : *std::max_element(scales.cbegin(), scales.cend());
        if (target <= 0.0) {
            return previous;
        }

        const qreal pending = validDpiScale(
            window->property(kPendingDpiScaleProperty).toDouble());
        const qint64 nowMs = displayClock().elapsed();
        if (pending <= 0.0 ||
            std::abs(pending - target) >= kDpiScaleTolerance) {
            window->setProperty(kPendingDpiScaleProperty, target);
            window->setProperty(kPendingDpiSinceProperty, nowMs);
            return previous;
        }

        const qint64 pendingSinceMs =
            window->property(kPendingDpiSinceProperty).toLongLong();
        if (pendingSinceMs <= 0 ||
            nowMs - pendingSinceMs < kDpiChangeConfirmationMs) {
            return previous;
        }

        window->setProperty(kStableDpiScaleProperty, target);
        clearPendingDpiScale(window);
        return target;
    }

    const qreal initial = strongestCurrentDpiScale(window);
    const qreal result = initial > 0.0 ? initial : 1.0;
    window->setProperty(kStableDpiScaleProperty, result);
    clearPendingDpiScale(window);
    return result;
}

bool shouldHandleNativeMessage(const MSG& message) {
    if (message.message == WM_DISPLAYCHANGE ||
        message.message == WM_DPICHANGED) {
        return true;
    }
    if (message.message == WM_SETTINGCHANGE) {
        return message.wParam == SPI_SETWORKAREA;
    }
    if (message.message == WM_POWERBROADCAST) {
        return message.wParam == PBT_APMSUSPEND ||
               message.wParam == PBT_APMRESUMESUSPEND ||
               message.wParam == PBT_APMRESUMEAUTOMATIC ||
               message.wParam == PBT_APMRESUMECRITICAL;
    }
    return false;
}

void markNativeDisplayMessage(const MSG& message) {
    if (message.message == WM_POWERBROADCAST &&
        message.wParam != PBT_APMSUSPEND) {
        markDisplayEnvironmentSettling(kResumeSettleMs);
        return;
    }
    markDisplayEnvironmentSettling(kDisplayChangeSettleMs);
}

bool isDisplayChangeEvent(const QEvent* event) {
    return event->type() == QEvent::ScreenChangeInternal ||
           event->type() == QEvent::DevicePixelRatioChange;
}

}  // namespace

DisplayStability::DisplayStability(QWidget* window,
                                   std::function<void()> refresh,
                                   bool periodicChecks,
                                   bool refreshOnApplicationActivate)
    : QObject(window),
      window_(window),
      refresh_(std::move(refresh)),
      refreshOnApplicationActivate_(
          refreshOnApplicationActivate) {
    refreshTimer_.setSingleShot(true);
    connect(&refreshTimer_, &QTimer::timeout, this,
            &DisplayStability::runRefreshPass);

    if (window_ != nullptr) {
        window_->winId();
        window_->installEventFilter(this);
        rememberNativeWindowDpiScale(window_);
        if (auto* handle = window_->windowHandle(); handle != nullptr) {
            handle->installEventFilter(this);
            connect(handle, &QWindow::screenChanged, this,
                    [this](QScreen*) {
                        markDisplayEnvironmentSettling(
                            kDisplayChangeSettleMs);
                        scheduleRefreshBurst();
                    });
        }
    }
    if (auto* application = QCoreApplication::instance();
        application != nullptr) {
        application->installEventFilter(this);
        application->installNativeEventFilter(this);
    }

    if (periodicChecks) {
        periodicTimer_.setInterval(900);
        connect(&periodicTimer_, &QTimer::timeout, this, [this] {
            if (window_ != nullptr && window_->isVisible() && refresh_) {
                refresh_();
            }
        });
        periodicTimer_.start();
    }
}

DisplayStability::~DisplayStability() {
    if (auto* application = QCoreApplication::instance();
        application != nullptr) {
        application->removeNativeEventFilter(this);
    }
}

bool DisplayStability::eventFilter(QObject* watched, QEvent* event) {
    auto* window = window_.data();
    if (isDisplayChangeEvent(event) &&
        (watched == window ||
         (window != nullptr && watched == window->windowHandle()))) {
        markDisplayEnvironmentSettling(kDisplayChangeSettleMs);
        scheduleRefreshBurst();
    } else if (refreshOnApplicationActivate_ &&
               event->type() == QEvent::ApplicationActivate &&
               window_ != nullptr && window_->isVisible()) {
        scheduleRefreshBurst();
    }
    return QObject::eventFilter(watched, event);
}

bool DisplayStability::nativeEventFilter(const QByteArray& eventType,
                                         void* message,
                                         qintptr* result) {
    Q_UNUSED(result)
    if (message == nullptr ||
        (eventType != QByteArrayLiteral("windows_generic_MSG") &&
         eventType != QByteArrayLiteral("windows_dispatcher_MSG"))) {
        return false;
    }

    const auto& nativeMessage = *static_cast<const MSG*>(message);
    const auto nativeWindow =
        window_ != nullptr ? reinterpret_cast<HWND>(window_->winId())
                           : nullptr;
    if (nativeMessage.hwnd != nativeWindow) {
        return false;
    }
    if (!shouldHandleNativeMessage(nativeMessage)) {
        return false;
    }

    markNativeDisplayMessage(nativeMessage);
    scheduleRefreshBurst();
    return false;
}

void DisplayStability::scheduleRefreshBurst() {
    if (refreshTimer_.isActive()) {
        return;
    }
    refreshPassIndex_ = 0;
    refreshTimer_.start(kRefreshDelaysMs.front());
}

void DisplayStability::runRefreshPass() {
    if (window_ == nullptr) {
        return;
    }

    if (refresh_) {
        refresh_();
    }

    ++refreshPassIndex_;
    if (refreshPassIndex_ <
        static_cast<int>(kRefreshDelaysMs.size())) {
        refreshTimer_.start(kRefreshDelaysMs.at(refreshPassIndex_));
    }
}

void rememberNativeWindowDpiScale(QWidget* window) {
    if (window == nullptr ||
        validDpiScale(window->property(kStableDpiScaleProperty).toDouble()) >
            0.0) {
        return;
    }

    const qreal scale = strongestCurrentDpiScale(window);
    if (scale > 0.0) {
        window->setProperty(kStableDpiScaleProperty, scale);
        clearPendingDpiScale(window);
    }
}

bool displayEnvironmentIsSettling() {
    return displayClock().elapsed() < gDisplaySettleUntilMs;
}

void enforceNativeWindowLogicalSize(QWidget* window,
                                    const QSize& logicalSize) {
    if (window == nullptr || !logicalSize.isValid() ||
        window->isMinimized()) {
        return;
    }

    const auto nativeWindow = reinterpret_cast<HWND>(window->winId());
    if (nativeWindow == nullptr) {
        return;
    }

    const qreal dpiScale = stableWindowDpiScale(window);
    const int expectedClientWidth = std::max(
        1, static_cast<int>(std::lround(logicalSize.width() * dpiScale)));
    const int expectedClientHeight = std::max(
        1, static_cast<int>(std::lround(logicalSize.height() * dpiScale)));

    RECT clientRect{};
    if (!GetClientRect(nativeWindow, &clientRect)) {
        return;
    }
    const int currentClientWidth =
        static_cast<int>(clientRect.right - clientRect.left);
    const int currentClientHeight =
        static_cast<int>(clientRect.bottom - clientRect.top);
    if (currentClientWidth == expectedClientWidth &&
        currentClientHeight == expectedClientHeight) {
        return;
    }

    RECT targetWindowRect{
        0, 0, expectedClientWidth, expectedClientHeight};
    if (!AdjustWindowRectExForDpi(
            &targetWindowRect,
            static_cast<DWORD>(GetWindowLongPtrW(nativeWindow, GWL_STYLE)),
            FALSE,
            static_cast<DWORD>(GetWindowLongPtrW(nativeWindow, GWL_EXSTYLE)),
            static_cast<UINT>(std::lround(96.0 * dpiScale)))) {
        return;
    }
    const int targetWindowWidth =
        static_cast<int>(targetWindowRect.right - targetWindowRect.left);
    const int targetWindowHeight =
        static_cast<int>(targetWindowRect.bottom - targetWindowRect.top);
    SetWindowPos(
        nativeWindow, nullptr, 0, 0, targetWindowWidth, targetWindowHeight,
        SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    window->updateGeometry();
    window->update();
}

void ensureWindowWithinAvailableScreen(QWidget* window) {
    if (window == nullptr || !window->isVisible() ||
        window->isMinimized()) {
        return;
    }

    const auto frame = window->frameGeometry();
    auto* screen = QGuiApplication::screenAt(frame.center());
    if (screen == nullptr) {
        screen = QGuiApplication::screenAt(window->pos());
    }
    if (screen == nullptr) {
        screen = QGuiApplication::primaryScreen();
    }
    if (screen == nullptr) {
        return;
    }

    const auto available = screen->availableGeometry();
    if (!available.isValid() || available.width() < 100 ||
        available.height() < 100) {
        return;
    }

    const int maxX = std::max(available.left(),
                              available.right() - frame.width() + 1);
    const int maxY = std::max(available.top(),
                              available.bottom() - frame.height() + 1);
    const int targetX =
        std::clamp(frame.left(), available.left(), maxX);
    const int targetY =
        std::clamp(frame.top(), available.top(), maxY);
    if (targetX != frame.left() || targetY != frame.top()) {
        window->move(window->pos() + QPoint(targetX - frame.left(),
                                            targetY - frame.top()));
    }
}

}  // namespace private_ime
