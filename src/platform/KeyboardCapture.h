#pragma once

#include <QObject>

#include <cstdint>
#include <functional>
#include <unordered_set>

namespace private_ime {

struct KeyStroke {
    std::uint32_t virtualKey = 0;
    std::uint32_t scanCode = 0;
    bool keyDown = false;
    bool injected = false;
    bool controlDown = false;
    bool altDown = false;
    bool shiftDown = false;
    bool windowsDown = false;
};

class KeyboardCapture : public QObject {
public:
    using Handler = std::function<bool(const KeyStroke&)>;

    explicit KeyboardCapture(QObject* parent = nullptr);
    ~KeyboardCapture() override;

    bool start(Handler handler);
    void stop();
    bool isRunning() const;

private:
    static long long __stdcall hookCallback(int code, unsigned long long wParam, long long lParam);
    static KeyboardCapture* activeInstance_;

    void* hook_ = nullptr;
    Handler handler_;
    std::unordered_set<std::uint32_t> suppressedKeys_;
};

}  // namespace private_ime

