#include "platform/KeyboardCapture.h"

#include <windows.h>

#include <utility>

namespace private_ime {

namespace {

constexpr std::uint32_t kInjectedMarker = 0x50524956;

bool isModifierDown(int virtualKey) {
    return (GetAsyncKeyState(virtualKey) & 0x8000) != 0;
}

}  // namespace

KeyboardCapture* KeyboardCapture::activeInstance_ = nullptr;

KeyboardCapture::KeyboardCapture(QObject* parent) : QObject(parent) {}

KeyboardCapture::~KeyboardCapture() {
    stop();
}

bool KeyboardCapture::start(Handler handler) {
    if (hook_ != nullptr) {
        handler_ = std::move(handler);
        return true;
    }

    handler_ = std::move(handler);
    activeInstance_ = this;
    hook_ = SetWindowsHookExW(WH_KEYBOARD_LL, &KeyboardCapture::hookCallback,
                              GetModuleHandleW(nullptr), 0);
    if (hook_ == nullptr) {
        activeInstance_ = nullptr;
        handler_ = {};
        return false;
    }
    return true;
}

void KeyboardCapture::stop() {
    if (hook_ != nullptr) {
        UnhookWindowsHookEx(static_cast<HHOOK>(hook_));
        hook_ = nullptr;
    }
    if (activeInstance_ == this) {
        activeInstance_ = nullptr;
    }
    suppressedKeys_.clear();
    handler_ = {};
}

bool KeyboardCapture::isRunning() const {
    return hook_ != nullptr;
}

long long __stdcall KeyboardCapture::hookCallback(int code,
                                                  unsigned long long wParam,
                                                  long long lParam) {
    if (code >= 0 && activeInstance_ != nullptr) {
        const auto* data = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
        const bool injected =
            data->flags & LLKHF_INJECTED || data->dwExtraInfo == kInjectedMarker;
        const bool keyDown =
            wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN;
        const bool keyUp = wParam == WM_KEYUP || wParam == WM_SYSKEYUP;

        if (!injected && (keyDown || keyUp)) {
            KeyStroke stroke;
            stroke.virtualKey = data->vkCode;
            stroke.scanCode = data->scanCode;
            stroke.keyDown = keyDown;
            stroke.injected = injected;
            stroke.controlDown = isModifierDown(VK_CONTROL);
            stroke.altDown = isModifierDown(VK_MENU);
            stroke.shiftDown = isModifierDown(VK_SHIFT);
            stroke.windowsDown =
                isModifierDown(VK_LWIN) || isModifierDown(VK_RWIN);

            if (activeInstance_->handler_ &&
                activeInstance_->handler_(stroke)) {
                if (keyDown) {
                    activeInstance_->suppressedKeys_.insert(stroke.virtualKey);
                }
                return 1;
            } else if (activeInstance_->suppressedKeys_.erase(stroke.virtualKey) > 0) {
                return 1;
            }
        }
    }

    return CallNextHookEx(static_cast<HHOOK>(activeInstance_ ? activeInstance_->hook_ : nullptr),
                          code, wParam, lParam);
}

}  // namespace private_ime

