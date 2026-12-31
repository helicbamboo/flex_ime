#pragma once

#include <QAbstractNativeEventFilter>
#include <QObject>
#include <QPointer>
#include <QSize>
#include <QTimer>

#include <functional>

class QEvent;
class QWidget;

namespace private_ime {

class DisplayStability final : public QObject,
                               public QAbstractNativeEventFilter {
public:
    DisplayStability(QWidget* window, std::function<void()> refresh,
                     bool periodicChecks,
                     bool refreshOnApplicationActivate = true);
    ~DisplayStability() override;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    bool nativeEventFilter(const QByteArray& eventType, void* message,
                           qintptr* result) override;

private:
    void scheduleRefreshBurst();
    void runRefreshPass();

    QPointer<QWidget> window_;
    std::function<void()> refresh_;
    QTimer refreshTimer_;
    QTimer periodicTimer_;
    int refreshPassIndex_ = 0;
    bool refreshOnApplicationActivate_ = true;
};

void rememberNativeWindowDpiScale(QWidget* window);
bool displayEnvironmentIsSettling();
void enforceNativeWindowLogicalSize(QWidget* window,
                                    const QSize& logicalSize);
void ensureWindowWithinAvailableScreen(QWidget* window);

}  // namespace private_ime
