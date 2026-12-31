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
    trayIcon_->setToolTip(QStringLiteral("弹性输入法 · 待机"));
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

void TrayController::setLanguageState(
    const InputLanguageState& languageState) {
    languageState_ = languageState;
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
    painter.drawText(pixmap.rect(), Qt::AlignCenter, QStringLiteral("F"));
    return QIcon(pixmap);
}

void TrayController::refreshStatus() {
    const auto mode = languageState_.displayName();
    const bool chinesePunctuation =
        !languageState_.isCustom() &&
        (punctuationMode_ == PunctuationMode::Chinese ||
         (punctuationMode_ == PunctuationMode::FollowLanguage &&
          languageState_.isChinese()));
    QString punctuation;
    switch (punctuationMode_) {
    case PunctuationMode::FollowLanguage:
        punctuation =
            chinesePunctuation
                ? QStringLiteral("标点跟随语言（中文）")
                : QStringLiteral("标点跟随语言（英文）");
        break;
    case PunctuationMode::Chinese:
        punctuation =
            languageState_.isCustom()
                ? QStringLiteral("固定中文标点（自定义组使用英文）")
                : QStringLiteral("固定中文标点");
        break;
    case PunctuationMode::English:
        punctuation = QStringLiteral("固定英文标点");
        break;
    }
    trayIcon_->setToolTip(
        active_ ? QStringLiteral("弹性输入法 · 接管中 · %1 · %2")
                      .arg(mode, punctuation)
                : QStringLiteral("弹性输入法 · 待机 · %1 · %2")
                      .arg(mode, punctuation));
    toggleAction_->setText(active_ ? QStringLiteral("停止接管输入")
                                    : QStringLiteral("开始接管输入"));
}

}  // namespace private_ime

