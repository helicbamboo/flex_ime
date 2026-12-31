#include "platform/FocusCapture.h"

#include <utility>

namespace private_ime {

FocusCapture* FocusCapture::activeInstance_ = nullptr;

FocusCapture::FocusCapture(QObject* parent) : QObject(parent) {}

FocusCapture::~FocusCapture() {
    stop();
}

bool FocusCapture::start(Handler handler) {
    if (hook_ != nullptr) {
        handler_ = std::move(handler);
        return true;
    }

    handler_ = std::move(handler);
    activeInstance_ = this;
    hook_ = SetWinEventHook(
        EVENT_OBJECT_FOCUS, EVENT_OBJECT_FOCUS, nullptr,
        &FocusCapture::winEventCallback, 0, 0,
        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    if (hook_ == nullptr) {
        activeInstance_ = nullptr;
        handler_ = {};
        return false;
    }
    return true;
}

void FocusCapture::stop() {
    if (hook_ != nullptr) {
        UnhookWinEvent(hook_);
        hook_ = nullptr;
    }
    if (activeInstance_ == this) {
        activeInstance_ = nullptr;
    }
    handler_ = {};
}

bool FocusCapture::isRunning() const {
    return hook_ != nullptr;
}

void CALLBACK FocusCapture::winEventCallback(
    HWINEVENTHOOK hook, DWORD event, HWND window, LONG objectId,
    LONG childId, DWORD eventThread, DWORD eventTime) {
    Q_UNUSED(hook)
    Q_UNUSED(objectId)
    Q_UNUSED(childId)
    Q_UNUSED(eventThread)
    Q_UNUSED(eventTime)

    if (event == EVENT_OBJECT_FOCUS && window != nullptr &&
        activeInstance_ != nullptr && activeInstance_->handler_) {
        activeInstance_->handler_(
            reinterpret_cast<std::uintptr_t>(window));
    }
}

}  // namespace private_ime
