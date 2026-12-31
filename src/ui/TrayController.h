#pragma once

#include "core/InputModes.h"

#include <QIcon>
#include <QObject>

class QAction;
class QSystemTrayIcon;

namespace private_ime {

class TrayController : public QObject {
    Q_OBJECT

public:
    explicit TrayController(QObject* parent = nullptr);

    void show();
    void setActive(bool active);
    void setLanguageState(const InputLanguageState& languageState);
    void setPunctuationMode(PunctuationMode punctuationMode);
    void showMessage(const QString& title, const QString& message);
    static QIcon applicationIcon();

signals:
    void openSettingsRequested();
    void toggleInputRequested();
    void quitRequested();

private:
    void refreshStatus();

    QSystemTrayIcon* trayIcon_ = nullptr;
    QAction* toggleAction_ = nullptr;
    bool active_ = false;
    InputLanguageState languageState_;
    PunctuationMode punctuationMode_ = PunctuationMode::FollowLanguage;
};

}  // namespace private_ime

