#include "platform/TextInjector.h"

#include <windows.h>

#include <vector>

namespace private_ime {

namespace {

constexpr ULONG_PTR kInjectedMarker = 0x50524956;

}  // namespace

bool TextInjector::sendText(const QString& text) {
    return replaceText(0, text);
}

bool TextInjector::replaceText(int backspaceCount, const QString& text) {
    if (text.isEmpty() && backspaceCount <= 0) {
        return true;
    }

    const auto* utf16 = reinterpret_cast<const wchar_t*>(text.utf16());
    std::vector<INPUT> inputs;
    inputs.reserve(
        static_cast<std::size_t>(backspaceCount + text.size()) * 2);

    for (int index = 0; index < backspaceCount; ++index) {
        INPUT down{};
        down.type = INPUT_KEYBOARD;
        down.ki.wVk = VK_BACK;
        down.ki.dwExtraInfo = kInjectedMarker;
        inputs.push_back(down);

        INPUT up{};
        up.type = INPUT_KEYBOARD;
        up.ki.wVk = VK_BACK;
        up.ki.dwFlags = KEYEVENTF_KEYUP;
        up.ki.dwExtraInfo = kInjectedMarker;
        inputs.push_back(up);
    }

    for (int index = 0; index < text.size(); ++index) {
        INPUT down{};
        down.type = INPUT_KEYBOARD;
        down.ki.wScan = utf16[index];
        down.ki.dwFlags = KEYEVENTF_UNICODE;
        down.ki.dwExtraInfo = kInjectedMarker;
        inputs.push_back(down);

        INPUT up{};
        up.type = INPUT_KEYBOARD;
        up.ki.wScan = utf16[index];
        up.ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
        up.ki.dwExtraInfo = kInjectedMarker;
        inputs.push_back(up);
    }

    const auto sent = SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
    return sent == inputs.size();
}

}  // namespace private_ime

