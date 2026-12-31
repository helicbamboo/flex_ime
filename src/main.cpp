#include "AppController.h"
#include "ui/TrayController.h"

#include <QApplication>
#include <QFont>
#include <QMessageBox>
#include <QSettings>

namespace {

void migrateLegacySettings() {
    QSettings current;
    if (!current.allKeys().isEmpty()) {
        return;
    }

    QSettings legacy(
        QSettings::NativeFormat,
        QSettings::UserScope,
        QStringLiteral("LocalPrototype"),
        QStringLiteral("PrivateImePrototype"));
    const auto keys = legacy.allKeys();
    if (legacy.status() != QSettings::NoError || keys.isEmpty()) {
        return;
    }

    for (const auto& key : keys) {
        current.setValue(key, legacy.value(key));
    }
    current.sync();
}

}  // namespace

int main(int argc, char* argv[]) {
    QApplication application(argc, argv);
    application.setOrganizationName(QStringLiteral("FlexIme"));
    application.setApplicationName(QStringLiteral("FlexIme"));
    application.setApplicationDisplayName(QStringLiteral("弹性输入法"));
    application.setApplicationVersion(QStringLiteral(FLEX_IME_VERSION));
    migrateLegacySettings();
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

