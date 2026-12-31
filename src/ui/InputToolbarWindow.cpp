#include "ui/InputToolbarWindow.h"

#include "ui/DisplayStability.h"

#include <QFontMetrics>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QScreen>
#include <QSettings>

#include <windows.h>

#include <algorithm>

namespace private_ime {

namespace {

constexpr int kWindowWidth = 360;
constexpr int kWindowHeight = 40;
constexpr int kControlHeight = 28;
constexpr int kControlTop = 6;
constexpr int kControlLeft = 12;
constexpr int kControlWidth = 76;
constexpr int kControlGap = 6;

QFont toolbarFont(int pointSize = 9,
                  QFont::Weight weight = QFont::DemiBold) {
    QFont font(QStringLiteral("Microsoft YaHei UI"));
    font.setPointSize(pointSize);
    font.setWeight(weight);
    return font;
}

}  // namespace

InputToolbarWindow::InputToolbarWindow(QWidget* parent) : QWidget(parent) {
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint |
                   Qt::WindowStaysOnTopHint |
                   Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setFocusPolicy(Qt::NoFocus);
    setFixedSize(kWindowWidth, kWindowHeight);
    setMouseTracking(true);

    winId();
    applyNativeWindowStyles();
    restorePosition();
    new DisplayStability(
        this, [this] { refreshDisplayMetrics(); }, true);
    refreshDisplayMetrics();
}

void InputToolbarWindow::setState(
    bool active, const InputLanguageState& languageState,
                                  PunctuationMode punctuationMode) {
    active_ = active;
    languageState_ = languageState;
    punctuationMode_ = punctuationMode;

    QString punctuationDescription;
    switch (punctuationMode_) {
    case PunctuationMode::FollowLanguage:
        punctuationDescription =
            effectiveChinesePunctuation()
                ? QStringLiteral("跟随语言（中文标点）")
                : QStringLiteral("跟随语言（英文标点）");
        break;
    case PunctuationMode::Chinese:
        punctuationDescription =
            languageState_.isCustom()
                ? QStringLiteral("中文标点（自定义语言组使用英文标点）")
                : QStringLiteral("中文标点");
        break;
    case PunctuationMode::English:
        punctuationDescription = QStringLiteral("英文标点");
        break;
    }
    setToolTip(
        QStringLiteral("当前语言：%1\n标点：%2\n"
                       "拖动空白处移动悬浮栏；点击项目切换输入状态。")
            .arg(languageState_.displayName(), punctuationDescription));
    update();
}

void InputToolbarWindow::showPersistent() {
    refreshDisplayMetrics();
    show();
    raise();
    ensureWindowWithinAvailableScreen(this);
    ensureTopmost();
}

void InputToolbarWindow::ensureTopmost() {
    if (!isVisible()) {
        return;
    }
    const auto window = reinterpret_cast<HWND>(winId());
    SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void InputToolbarWindow::paintEvent(QPaintEvent* event) {
    Q_UNUSED(event)

    QPainter painter(this);

    painter.setPen(QPen(QColor(34, 47, 41, 78), 1.0));
    painter.setBrush(QColor(255, 255, 255, 248));
    painter.drawRect(QRectF(0.5, 0.5, width() - 1.0, height() - 1.0));

    const auto drawControl =
        [this, &painter](Control control, const QString& text,
                         const QColor& accent) {
            const auto box = controlRect(control);
            const bool hovered = hoveredControl_ == control;
            painter.setPen(QPen(QColor(52, 65, 58, hovered ? 92 : 50), 1.0));
            painter.setBrush(
                hovered ? QColor(239, 244, 241) : QColor(250, 250, 247));
            painter.drawRect(
                QRectF(box).adjusted(0.5, 0.5, -0.5, -0.5));

            painter.setPen(Qt::NoPen);
            painter.setBrush(accent);
            painter.drawRect(
                QRectF(box.left() + 6, box.top() + 6, 3,
                       box.height() - 12));

            painter.setFont(toolbarFont());
            painter.setPen(QColor(35, 48, 42));
            painter.drawText(
                box.adjusted(13, 0, -5, 0),
                Qt::AlignLeft | Qt::AlignVCenter, text);
        };

    drawControl(
        Control::Active,
        active_ ? QStringLiteral("接管 开") : QStringLiteral("接管 关"),
        active_ ? QColor(26, 107, 88) : QColor(116, 111, 105));
    drawControl(
        Control::Mode,
        QFontMetrics(toolbarFont()).elidedText(
            languageState_.displayName(), Qt::ElideRight,
            kControlWidth - 24),
        languageState_.isChinese()
            ? QColor(26, 107, 88)
            : (languageState_.isCustom() ? QColor(132, 91, 49)
                                         : QColor(67, 94, 132)));
    QString punctuationText;
    QColor punctuationAccent;
    switch (punctuationMode_) {
    case PunctuationMode::FollowLanguage:
        punctuationText = QStringLiteral("标点 自动");
        punctuationAccent = QColor(79, 105, 90);
        break;
    case PunctuationMode::Chinese:
        punctuationText = QStringLiteral("标点 中");
        punctuationAccent = QColor(132, 91, 49);
        break;
    case PunctuationMode::English:
        punctuationText = QStringLiteral("标点 EN");
        punctuationAccent = QColor(67, 94, 132);
        break;
    }
    drawControl(Control::Punctuation, punctuationText, punctuationAccent);
    drawControl(Control::Settings, QStringLiteral("设置"),
                QColor(89, 98, 93));

    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(139, 148, 142));
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 2; ++column) {
            painter.drawRect(
                QRect(width() - 19 + column * 5, 14 + row * 5, 2, 2));
        }
    }
}

void InputToolbarWindow::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }

    pressedControl_ = controlAt(event->position().toPoint());
    if (pressedControl_ == Control::None) {
        dragging_ = true;
        dragOffset_ =
            event->globalPosition().toPoint() - frameGeometry().topLeft();
    }
    event->accept();
}

void InputToolbarWindow::mouseMoveEvent(QMouseEvent* event) {
    if (dragging_) {
        move(event->globalPosition().toPoint() - dragOffset_);
        event->accept();
        return;
    }

    const auto hovered = controlAt(event->position().toPoint());
    if (hoveredControl_ != hovered) {
        hoveredControl_ = hovered;
        setCursor(hovered == Control::None ? Qt::ArrowCursor
                                           : Qt::PointingHandCursor);
        update();
    }
    event->accept();
}

void InputToolbarWindow::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        QWidget::mouseReleaseEvent(event);
        return;
    }

    if (dragging_) {
        dragging_ = false;
        savePosition();
        event->accept();
        return;
    }

    const auto releasedControl =
        controlAt(event->position().toPoint());
    const auto clickedControl =
        releasedControl == pressedControl_ ? releasedControl : Control::None;
    pressedControl_ = Control::None;
    switch (clickedControl) {
    case Control::Active:
        emit activeToggleRequested();
        break;
    case Control::Mode:
        emit languageModeToggleRequested();
        break;
    case Control::Punctuation:
        emit punctuationModeToggleRequested();
        break;
    case Control::Settings:
        emit settingsRequested();
        break;
    case Control::None:
        break;
    }
    event->accept();
}

void InputToolbarWindow::leaveEvent(QEvent* event) {
    if (!dragging_) {
        hoveredControl_ = Control::None;
        setCursor(Qt::ArrowCursor);
        update();
    }
    QWidget::leaveEvent(event);
}

QRect InputToolbarWindow::controlRect(Control control) const {
    const auto columnRect = [](int column) {
        return QRect(kControlLeft +
                         column * (kControlWidth + kControlGap),
                     kControlTop, kControlWidth, kControlHeight);
    };

    switch (control) {
    case Control::Active:
        return columnRect(0);
    case Control::Mode:
        return columnRect(1);
    case Control::Punctuation:
        return columnRect(2);
    case Control::Settings:
        return columnRect(3);
    case Control::None:
        return {};
    }
    return {};
}

InputToolbarWindow::Control InputToolbarWindow::controlAt(
    const QPoint& position) const {
    constexpr Control controls[] = {
        Control::Active,
        Control::Mode,
        Control::Punctuation,
        Control::Settings,
    };
    for (const auto control : controls) {
        if (controlRect(control).contains(position)) {
            return control;
        }
    }
    return Control::None;
}

bool InputToolbarWindow::effectiveChinesePunctuation() const {
    if (languageState_.isCustom()) {
        return false;
    }
    switch (punctuationMode_) {
    case PunctuationMode::FollowLanguage:
        return languageState_.isChinese();
    case PunctuationMode::Chinese:
        return true;
    case PunctuationMode::English:
        return false;
    }
    return false;
}

void InputToolbarWindow::applyNativeWindowStyles() {
    const auto window = reinterpret_cast<HWND>(winId());
    auto styles = GetWindowLongPtrW(window, GWL_EXSTYLE);
    styles |= WS_EX_NOACTIVATE;
    styles |= WS_EX_TOOLWINDOW;
    SetWindowLongPtrW(window, GWL_EXSTYLE, styles);
}

void InputToolbarWindow::restorePosition() {
    QSettings settings;
    const auto saved = settings.value(QStringLiteral("toolbar/position"));
    if (saved.canConvert<QPoint>()) {
        const auto savedPosition = saved.toPoint();
        const auto screen = QGuiApplication::screenAt(savedPosition);
        if (screen != nullptr) {
            const auto available = screen->availableGeometry();
            const auto x = std::clamp(
                savedPosition.x(), available.left(),
                std::max(available.left(),
                         available.right() - width() + 1));
            const auto y = std::clamp(
                savedPosition.y(), available.top(),
                std::max(available.top(),
                         available.bottom() - height() + 1));
            move(x, y);
            return;
        }
    }

    const auto screen = QGuiApplication::primaryScreen();
    if (screen == nullptr) {
        return;
    }
    const auto available = screen->availableGeometry();
    move(std::max(available.left(), available.right() - width() - 24),
         std::max(available.top(), available.bottom() - height() - 24));
}

void InputToolbarWindow::savePosition() const {
    QSettings settings;
    settings.setValue(QStringLiteral("toolbar/position"), pos());
}

void InputToolbarWindow::refreshDisplayMetrics() {
    setFixedSize(kWindowWidth, kWindowHeight);
    enforceNativeWindowLogicalSize(
        this, QSize(kWindowWidth, kWindowHeight));
    ensureWindowWithinAvailableScreen(this);
}

}  // namespace private_ime
