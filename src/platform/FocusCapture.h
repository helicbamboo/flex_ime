#pragma once

#include <QObject>

#include <windows.h>

#include <cstdint>
#include <functional>

namespace private_ime {

class FocusCapture : public QObject {
public:
    using Handler = std::function<void(std::uintptr_t)>;

    explicit FocusCapture(QObject* parent = nullptr);
    ~FocusCapture() override;

    bool start(Handler handler);
    void stop();
    bool isRunning() const;

private:
    static void CALLBACK winEventCallback(
        HWINEVENTHOOK hook, DWORD event, HWND window, LONG objectId,
        LONG childId, DWORD eventThread, DWORD eventTime);
    static FocusCapture* activeInstance_;

    HWINEVENTHOOK hook_ = nullptr;
    Handler handler_;
};

}  // namespace private_ime
