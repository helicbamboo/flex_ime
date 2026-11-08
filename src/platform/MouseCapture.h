#pragma once

#include <QObject>

#include <functional>

namespace private_ime {

class MouseCapture : public QObject {
public:
    using Handler = std::function<void()>;

    explicit MouseCapture(QObject* parent = nullptr);
    ~MouseCapture() override;

    bool start(Handler handler);
    void stop();
    bool isRunning() const;

private:
    static long long __stdcall hookCallback(
        int code, unsigned long long wParam, long long lParam);
    static MouseCapture* activeInstance_;

    void* hook_ = nullptr;
    Handler handler_;
};

}  // namespace private_ime
