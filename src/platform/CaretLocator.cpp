#include "platform/CaretLocator.h"

#include <windows.h>
#include <UIAutomation.h>

#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace private_ime {

namespace {

using Microsoft::WRL::ComPtr;

class ScopedComApartment {
public:
    ScopedComApartment()
        : result_(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) {}

    ~ScopedComApartment() {
        if (SUCCEEDED(result_)) {
            CoUninitialize();
        }
    }

    bool usable() const {
        return SUCCEEDED(result_) || result_ == RPC_E_CHANGED_MODE;
    }

private:
    HRESULT result_ = E_FAIL;
};

class ScopedSafeArray {
public:
    explicit ScopedSafeArray(SAFEARRAY* value) : value_(value) {}

    ~ScopedSafeArray() {
        if (value_ != nullptr) {
            SafeArrayDestroy(value_);
        }
    }

    ScopedSafeArray(const ScopedSafeArray&) = delete;
    ScopedSafeArray& operator=(const ScopedSafeArray&) = delete;

    SAFEARRAY* get() const {
        return value_;
    }

private:
    SAFEARRAY* value_ = nullptr;
};

std::vector<RECT> screenRectangles(IUIAutomationTextRange* range) {
    if (range == nullptr) {
        return {};
    }

    SAFEARRAY* rawRectangles = nullptr;
    if (FAILED(range->GetBoundingRectangles(&rawRectangles)) ||
        rawRectangles == nullptr) {
        return {};
    }
    ScopedSafeArray rectangles(rawRectangles);

    LONG lowerBound = 0;
    LONG upperBound = -1;
    if (FAILED(SafeArrayGetLBound(rectangles.get(), 1, &lowerBound)) ||
        FAILED(SafeArrayGetUBound(rectangles.get(), 1, &upperBound)) ||
        upperBound < lowerBound) {
        return {};
    }

    double* values = nullptr;
    if (FAILED(SafeArrayAccessData(
            rectangles.get(), reinterpret_cast<void**>(&values)))) {
        return {};
    }

    std::vector<RECT> result;
    const LONG valueCount = upperBound - lowerBound + 1;
    result.reserve(static_cast<std::size_t>(valueCount / 4));
    for (LONG offset = 0; offset + 3 < valueCount; offset += 4) {
        const double left = values[offset];
        const double top = values[offset + 1];
        const double width = values[offset + 2];
        const double height = values[offset + 3];
        if (!std::isfinite(left) || !std::isfinite(top) ||
            !std::isfinite(width) || !std::isfinite(height) ||
            width < 0.0 || height <= 0.0) {
            continue;
        }

        result.push_back(RECT{
            static_cast<LONG>(std::floor(left)),
            static_cast<LONG>(std::floor(top)),
            static_cast<LONG>(std::ceil(left + width)),
            static_cast<LONG>(std::ceil(top + height))});
    }

    SafeArrayUnaccessData(rectangles.get());
    return result;
}

std::optional<QPoint> anchorFromRangeEdge(
    IUIAutomationTextRange* range, bool useRightEdge) {
    const auto rectangles = screenRectangles(range);
    if (rectangles.empty()) {
        return std::nullopt;
    }

    const auto& rectangle =
        useRightEdge ? rectangles.back() : rectangles.front();
    return QPoint(
        static_cast<int>(useRightEdge ? rectangle.right : rectangle.left),
        static_cast<int>(rectangle.bottom));
}

std::optional<QPoint> anchorFromTextRange(IUIAutomationTextRange* range) {
    if (const auto anchor = anchorFromRangeEdge(range, false)) {
        return anchor;
    }
    if (range == nullptr) {
        return std::nullopt;
    }

    ComPtr<IUIAutomationTextRange> previousCharacter;
    if (SUCCEEDED(range->Clone(previousCharacter.GetAddressOf())) &&
        previousCharacter != nullptr) {
        int moved = 0;
        if (SUCCEEDED(previousCharacter->MoveEndpointByUnit(
                TextPatternRangeEndpoint_Start, TextUnit_Character, -1,
                &moved)) &&
            moved != 0) {
            if (const auto anchor =
                    anchorFromRangeEdge(previousCharacter.Get(), true)) {
                return anchor;
            }
        }
    }

    ComPtr<IUIAutomationTextRange> nextCharacter;
    if (SUCCEEDED(range->Clone(nextCharacter.GetAddressOf())) &&
        nextCharacter != nullptr) {
        int moved = 0;
        if (SUCCEEDED(nextCharacter->MoveEndpointByUnit(
                TextPatternRangeEndpoint_End, TextUnit_Character, 1,
                &moved)) &&
            moved != 0) {
            return anchorFromRangeEdge(nextCharacter.Get(), false);
        }
    }
    return std::nullopt;
}

std::optional<QPoint> anchorFromSelection(
    IUIAutomationTextPattern* textPattern) {
    if (textPattern == nullptr) {
        return std::nullopt;
    }

    IUIAutomationTextRangeArray* rawRanges = nullptr;
    if (FAILED(textPattern->GetSelection(&rawRanges)) ||
        rawRanges == nullptr) {
        return std::nullopt;
    }
    ComPtr<IUIAutomationTextRangeArray> ranges;
    ranges.Attach(rawRanges);

    int rangeCount = 0;
    if (FAILED(ranges->get_Length(&rangeCount)) || rangeCount <= 0) {
        return std::nullopt;
    }

    ComPtr<IUIAutomationTextRange> range;
    if (FAILED(ranges->GetElement(0, range.GetAddressOf())) ||
        range == nullptr) {
        return std::nullopt;
    }
    return anchorFromTextRange(range.Get());
}

bool belongsToTargetWindow(HWND window, HWND targetWindow) {
    if (window == nullptr || targetWindow == nullptr ||
        !IsWindow(window) || !IsWindow(targetWindow)) {
        return false;
    }

    const auto windowRoot = GetAncestor(window, GA_ROOT);
    const auto targetRoot = GetAncestor(targetWindow, GA_ROOT);
    return window == targetWindow || targetRoot == windowRoot;
}

std::optional<QPoint> locateWithUiAutomation(HWND targetWindow) {
    ScopedComApartment com;
    if (!com.usable()) {
        return std::nullopt;
    }

    ComPtr<IUIAutomation> automation;
    if (FAILED(CoCreateInstance(
            CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(automation.GetAddressOf()))) ||
        automation == nullptr) {
        return std::nullopt;
    }

    ComPtr<IUIAutomationElement> focusedElement;
    if (FAILED(automation->GetFocusedElement(
            focusedElement.GetAddressOf())) ||
        focusedElement == nullptr) {
        return std::nullopt;
    }

    int focusedProcessId = 0;
    if (FAILED(focusedElement->get_CurrentProcessId(&focusedProcessId))) {
        return std::nullopt;
    }

    const auto focusedWindow = GetForegroundWindow();
    if (focusedWindow != targetWindow) {
        return std::nullopt;
    }

    DWORD targetProcessId = 0;
    GetWindowThreadProcessId(targetWindow, &targetProcessId);
    if (targetProcessId == 0 ||
        static_cast<DWORD>(focusedProcessId) != targetProcessId) {
        return std::nullopt;
    }

    ComPtr<IUIAutomationTextPattern2> textPattern2;
    if (SUCCEEDED(focusedElement->GetCurrentPatternAs(
            UIA_TextPattern2Id, IID_PPV_ARGS(textPattern2.GetAddressOf()))) &&
        textPattern2 != nullptr) {
        BOOL isActive = FALSE;
        ComPtr<IUIAutomationTextRange> caretRange;
        if (SUCCEEDED(textPattern2->GetCaretRange(
                &isActive, caretRange.GetAddressOf())) &&
            caretRange != nullptr) {
            if (const auto anchor = anchorFromTextRange(caretRange.Get())) {
                return anchor;
            }
        }

        if (const auto anchor =
                anchorFromSelection(textPattern2.Get())) {
            return anchor;
        }
    }

    ComPtr<IUIAutomationTextPattern> textPattern;
    if (SUCCEEDED(focusedElement->GetCurrentPatternAs(
            UIA_TextPatternId, IID_PPV_ARGS(textPattern.GetAddressOf()))) &&
        textPattern != nullptr) {
        if (const auto anchor = anchorFromSelection(textPattern.Get())) {
            return anchor;
        }
    }

    RECT focusedRect{};
    RECT targetRect{};
    if (SUCCEEDED(
            focusedElement->get_CurrentBoundingRectangle(&focusedRect)) &&
        GetWindowRect(targetWindow, &targetRect) &&
        !IsRectEmpty(&focusedRect)) {
        const int focusedWidth = focusedRect.right - focusedRect.left;
        const int focusedHeight = focusedRect.bottom - focusedRect.top;
        const int targetWidth = targetRect.right - targetRect.left;
        const int targetHeight = targetRect.bottom - targetRect.top;

        const bool overlapsTarget =
            focusedRect.left < targetRect.right &&
            focusedRect.right > targetRect.left &&
            focusedRect.top < targetRect.bottom &&
            focusedRect.bottom > targetRect.top;
        const bool compactControl =
            focusedWidth <= std::max(320, targetWidth * 3 / 4) &&
            focusedHeight <= std::max(120, targetHeight / 2);
        if (overlapsTarget && compactControl) {
            return QPoint(
                static_cast<int>(focusedRect.left),
                static_cast<int>(focusedRect.bottom));
        }
    }
    return std::nullopt;
}

}  // namespace

std::optional<QPoint> CaretLocator::locateForWindow(
    std::uintptr_t targetWindowValue) {
    const auto targetWindow =
        reinterpret_cast<HWND>(targetWindowValue);
    if (targetWindow == nullptr || !IsWindow(targetWindow)) {
        return std::nullopt;
    }

    const auto threadId = GetWindowThreadProcessId(targetWindow, nullptr);
    GUITHREADINFO threadInfo{};
    threadInfo.cbSize = sizeof(GUITHREADINFO);

    if (threadId != 0 && GetGUIThreadInfo(threadId, &threadInfo)) {
        const auto caretWindow =
            threadInfo.hwndCaret != nullptr ? threadInfo.hwndCaret : threadInfo.hwndFocus;
        if (belongsToTargetWindow(caretWindow, targetWindow) &&
            !IsRectEmpty(&threadInfo.rcCaret)) {
            POINT caretPoint{threadInfo.rcCaret.left, threadInfo.rcCaret.bottom};
            if (ClientToScreen(caretWindow, &caretPoint)) {
                return QPoint(caretPoint.x, caretPoint.y) + QPoint(2, 5);
            }
        }
    }

    if (const auto anchor = locateWithUiAutomation(targetWindow)) {
        return anchor;
    }

    return std::nullopt;
}

QPoint CaretLocator::fallbackNearCursor() {
    POINT cursor{};
    GetCursorPos(&cursor);
    return QPoint(cursor.x, cursor.y) + QPoint(18, 22);
}

}  // namespace private_ime

