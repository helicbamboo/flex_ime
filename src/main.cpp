#include "AppController.h"
#include "ui/TrayController.h"

#include <QApplication>
#include <QFont>
#include <QMessageBox>

int main(int argc, char* argv[]) {
    QApplication application(argc, argv);
    application.setApplicationName(QStringLiteral("PrivateImePrototype"));
    application.setApplicationDisplayName(QStringLiteral("私序输入"));
    application.setOrganizationName(QStringLiteral("LocalPrototype"));
    application.setApplicationVersion(QStringLiteral("0.1.0"));
    application.setQuitOnLastWindowClosed(false);
    application.setStyle(QStringLiteral("Fusion"));

    QFont appFont(QStringLiteral("Microsoft YaHei UI"));
    appFont.setPointSize(10);
    application.setFont(appFont);
    application.setWindowIcon(private_ime::TrayController::applicationIcon());

    const auto arguments = application.arguments();
    const bool showSettings = arguments.contains(QStringLiteral("--settings"));
    const bool startActive = arguments.contains(QStringLiteral("--active"));

    private_ime::AppController controller;
    if (!controller.initialize(showSettings, startActive)) {
        return 1;
    }

    return application.exec();
}

