#pragma once

#include "core/InputModes.h"

#include <QPoint>
#include <QWidget>

class QEvent;
class QMouseEvent;

namespace private_ime {

class InputToolbarWindow : public QWidget {
    Q_OBJECT

public:
    explicit InputToolbarWindow(QWidget* parent = nullptr);

    void setState(bool active, const InputLanguageState& languageState,
                  PunctuationMode punctuationMode);
    void showPersistent();
    void ensureTopmost();

signals:
    void activeToggleRequested();
    void languageModeToggleRequested();
    void punctuationModeToggleRequested();
    void settingsRequested();

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    enum class Control {
        None,
        Active,
        Mode,
        Punctuation,
        Settings,
    };

    QRect controlRect(Control control) const;
    Control controlAt(const QPoint& position) const;
    bool effectiveChinesePunctuation() const;
    void applyNativeWindowStyles();
    void restorePosition();
    void savePosition() const;
    void refreshDisplayMetrics();

    bool active_ = false;
    InputLanguageState languageState_;
    PunctuationMode punctuationMode_ = PunctuationMode::FollowLanguage;
    bool dragging_ = false;
    Control hoveredControl_ = Control::None;
    Control pressedControl_ = Control::None;
    QPoint dragOffset_;
};

}  // namespace private_ime
