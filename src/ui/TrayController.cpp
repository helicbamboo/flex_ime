#include "ui/TrayController.h"

#include <QAction>
#include <QMenu>
#include <QPainter>
#include <QPixmap>
#include <QSystemTrayIcon>

namespace private_ime {

TrayController::TrayController(QObject* parent) : QObject(parent) {
    auto* menu = new QMenu;

    auto* openAction = menu->addAction(QStringLiteral("打开设置"));
    toggleAction_ = menu->addAction(QStringLiteral("接管输入"));
    menu->addSeparator();
    auto* quitAction = menu->addAction(QStringLiteral("退出"));

    connect(openAction, &QAction::triggered, this, &TrayController::openSettingsRequested);
    connect(toggleAction_, &QAction::triggered, this, &TrayController::toggleInputRequested);
    connect(quitAction, &QAction::triggered, this, &TrayController::quitRequested);

    trayIcon_ = new QSystemTrayIcon(applicationIcon(), this);
    trayIcon_->setToolTip(QStringLiteral("私序输入 · 待机"));
    trayIcon_->setContextMenu(menu);
    setActive(false);

    connect(trayIcon_, &QSystemTrayIcon::activated, this,
            [this](QSystemTrayIcon::ActivationReason reason) {
                if (reason == QSystemTrayIcon::DoubleClick ||
                    reason == QSystemTrayIcon::Trigger) {
                    emit openSettingsRequested();
                }
            });
}

void TrayController::show() {
    trayIcon_->show();
}

void TrayController::setActive(bool active) {
    active_ = active;
    refreshStatus();
}

void TrayController::setInputMode(bool chineseMode) {
    chineseMode_ = chineseMode;
    refreshStatus();
}

void TrayController::setPunctuationMode(PunctuationMode punctuationMode) {
    punctuationMode_ = punctuationMode;
    refreshStatus();
}

void TrayController::showMessage(const QString& title, const QString& message) {
    if (QSystemTrayIcon::supportsMessages()) {
        trayIcon_->showMessage(title, message, applicationIcon(), 1800);
    }
}

QIcon TrayController::applicationIcon() {
    QPixmap pixmap(64, 64);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(25, 98, 81));
    painter.drawRect(QRectF(4, 4, 56, 56));

    QFont font(QStringLiteral("Microsoft YaHei UI"));
    font.setPointSize(27);
    font.setWeight(QFont::Bold);
    painter.setFont(font);
    painter.setPen(QColor(248, 249, 245));
    painter.drawText(pixmap.rect(), Qt::AlignCenter, QStringLiteral("序"));
    return QIcon(pixmap);
}

void TrayController::refreshStatus() {
    const auto mode =
        chineseMode_ ? QStringLiteral("中文") : QStringLiteral("英文");
    QString punctuation;
    switch (punctuationMode_) {
    case PunctuationMode::FollowLanguage:
        punctuation =
            chineseMode_ ? QStringLiteral("标点跟随语言（中文）")
                         : QStringLiteral("标点跟随语言（英文）");
        break;
    case PunctuationMode::Chinese:
        punctuation = QStringLiteral("固定中文标点");
        break;
    case PunctuationMode::English:
        punctuation = QStringLiteral("固定英文标点");
        break;
    }
    trayIcon_->setToolTip(
        active_ ? QStringLiteral("私序输入 · 接管中 · %1 · %2")
                      .arg(mode, punctuation)
                : QStringLiteral("私序输入 · 待机 · %1 · %2")
                      .arg(mode, punctuation));
    toggleAction_->setText(active_ ? QStringLiteral("停止接管输入")
                                    : QStringLiteral("开始接管输入"));
}

}  // namespace private_ime

