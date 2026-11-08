#include "platform/MouseCapture.h"

#include <windows.h>

#include <utility>

namespace private_ime {

namespace {

bool isMouseButtonDown(unsigned long long message) {
    switch (message) {
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
    case WM_XBUTTONDOWN:
        return true;
    default:
        return false;
    }
}

}  // namespace

MouseCapture* MouseCapture::activeInstance_ = nullptr;

MouseCapture::MouseCapture(QObject* parent) : QObject(parent) {}

MouseCapture::~MouseCapture() {
    stop();
}

bool MouseCapture::start(Handler handler) {
    if (hook_ != nullptr) {
        handler_ = std::move(handler);
        return true;
    }

    handler_ = std::move(handler);
    activeInstance_ = this;
    hook_ = SetWindowsHookExW(
        WH_MOUSE_LL, &MouseCapture::hookCallback,
        GetModuleHandleW(nullptr), 0);
    if (hook_ == nullptr) {
        activeInstance_ = nullptr;
        handler_ = {};
        return false;
    }
    return true;
}

void MouseCapture::stop() {
    if (hook_ != nullptr) {
        UnhookWindowsHookEx(static_cast<HHOOK>(hook_));
        hook_ = nullptr;
    }
    if (activeInstance_ == this) {
        activeInstance_ = nullptr;
    }
    handler_ = {};
}

bool MouseCapture::isRunning() const {
    return hook_ != nullptr;
}

long long __stdcall MouseCapture::hookCallback(
    int code, unsigned long long wParam, long long lParam) {
    if (code >= 0 && activeInstance_ != nullptr &&
        isMouseButtonDown(wParam)) {
        const auto* data =
            reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
        if (data != nullptr && !(data->flags & LLMHF_INJECTED) &&
            activeInstance_->handler_) {
            activeInstance_->handler_();
        }
    }

    return CallNextHookEx(
        static_cast<HHOOK>(
            activeInstance_ != nullptr ? activeInstance_->hook_
                                       : nullptr),
        code, wParam, lParam);
}

}  // namespace private_ime
