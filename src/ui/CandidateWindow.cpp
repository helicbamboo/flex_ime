#include "ui/CandidateWindow.h"

#include <QFontMetrics>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSet>

#include <windows.h>

#include <algorithm>

namespace private_ime {

namespace {

constexpr int kPageSize = 8;
constexpr int kCandidateWidth = 88;
constexpr int kCandidateGap = 4;
constexpr int kHorizontalMargin = 14;
constexpr int kCandidateTextLeft = 23;
constexpr int kCandidateTextRightPadding = 12;
constexpr int kCandidateHeight = 44;
constexpr int kCompositionHeight = 32;
constexpr int kPanelGap = 6;
constexpr int kCandidatePanelTop = kCompositionHeight + kPanelGap;
constexpr int kCandidatePanelHeight = 56;
constexpr int kWindowHeight = kCandidatePanelTop + kCandidatePanelHeight;

QFont uiFont(int pointSize = 10, QFont::Weight weight = QFont::Normal) {
    QFont font(QStringLiteral("Microsoft YaHei UI"));
    font.setPointSize(pointSize);
    font.setWeight(weight);
    return font;
}

QString standardLevelMarker(int level) {
    switch (level) {
    case 1:
        return QStringLiteral("一");
    case 2:
        return QStringLiteral("二");
    case 3:
        return QStringLiteral("三");
    default:
        return QStringLiteral("扩");
    }
}

QColor standardLevelColor(int level) {
    switch (level) {
    case 1:
        return QColor(26, 107, 88);
    case 2:
        return QColor(67, 94, 132);
    case 3:
        return QColor(132, 91, 49);
    default:
        return QColor(116, 111, 105);
    }
}

struct MarkedRawInput {
    QString text;
    int caretPosition = 0;
    QVector<int> syllableMarkerPositions;
    int cutoffMarkerPosition = -1;
};

MarkedRawInput markRawInput(
    const QString& rawInput, int compositionCursor,
    const QVector<int>& syllableBoundaryOffsets, int segmentationCutoff) {
    QSet<int> boundaries;
    for (const int boundary : syllableBoundaryOffsets) {
        if (boundary > 0 && boundary < rawInput.size()) {
            boundaries.insert(boundary);
        }
    }

    const int cutoff =
        segmentationCutoff >= 0
            ? std::clamp(segmentationCutoff, 0,
                         static_cast<int>(rawInput.size()))
            : -1;
    const int cursor =
        std::clamp(compositionCursor, 0, static_cast<int>(rawInput.size()));

    MarkedRawInput marked;
    marked.text.reserve(rawInput.size() + boundaries.size() + (cutoff >= 0));
    for (int position = 0; position <= rawInput.size(); ++position) {
        if (boundaries.contains(position)) {
            marked.syllableMarkerPositions.append(marked.text.size());
            marked.text.append(QLatin1Char('\''));
        }
        if (position == cutoff) {
            marked.cutoffMarkerPosition = marked.text.size();
            marked.text.append(QLatin1Char('|'));
        }
        if (position == cursor) {
            marked.caretPosition = marked.text.size();
        }
        if (position < rawInput.size()) {
            marked.text.append(rawInput.at(position));
        }
    }
    return marked;
}

}  // namespace

CandidateWindow::CandidateWindow(QWidget* parent) : QWidget(parent) {
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint |
                   Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);

    winId();
    applyNativeWindowStyles();

    caretTimer_.setInterval(530);
    connect(&caretTimer_, &QTimer::timeout, this, [this] {
        caretVisible_ = !caretVisible_;
        update();
    });
}

void CandidateWindow::showCandidates(const QString& stagedText,
                                     const QString& rawInput,
                                     int compositionCursor,
                                     const QVector<int>& syllableBoundaryOffsets,
                                     int segmentationCutoff,
                                     const QVector<RankedCandidate>& candidates,
                                     int selectedIndex,
                                     int page,
                                     int pageCount,
                                     bool chineseMode,
                                     const QPoint& anchor) {
    stagedText_ = stagedText;
    rawInput_ = rawInput;
    const auto markedRawInput =
        markRawInput(rawInput_, compositionCursor, syllableBoundaryOffsets,
                     segmentationCutoff);
    displayedRawInput_ = markedRawInput.text;
    displayedCompositionCursor_ = markedRawInput.caretPosition;
    syllableMarkerPositions_ = markedRawInput.syllableMarkerPositions;
    cutoffMarkerPosition_ = markedRawInput.cutoffMarkerPosition;
    candidates_ = candidates;
    const int candidateCount = static_cast<int>(candidates_.size());
    selectedIndex_ = std::clamp(selectedIndex, 0, std::max(0, candidateCount - 1));
    page_ = page;
    pageCount_ = std::max(1, pageCount);
    chineseMode_ = chineseMode;

    const auto candidateFont = uiFont(11, QFont::Normal);
    const auto candidateMetrics = QFontMetrics(candidateFont);
    candidateWidths_.clear();
    candidateWidths_.reserve(candidateCount);
    int rowWidth = kHorizontalMargin * 2;
    for (const auto& candidate : candidates_) {
        const int candidateWidth =
            kCandidateTextLeft +
            candidateMetrics.horizontalAdvance(candidate.definition.text) +
            kCandidateTextRightPadding;
        candidateWidths_.append(candidateWidth);
        rowWidth += candidateWidth;
    }
    if (candidateCount > 1) {
        rowWidth += (candidateCount - 1) * kCandidateGap;
    }

    const int width = std::max(380, rowWidth);
    const auto compositionMetrics =
        QFontMetrics(uiFont(10, QFont::DemiBold));
    const int pageIndicatorWidth = pageCount_ > 1 ? 54 : 0;
    const int compositionTextWidth =
        compositionMetrics.horizontalAdvance(stagedText_) +
        compositionMetrics.horizontalAdvance(displayedRawInput_);
    compositionWidth_ = std::clamp(
        28 + compositionTextWidth + pageIndicatorWidth, 220, width);
    setFixedSize(width, kWindowHeight);
    revealWithoutActivation();
    placeAt(anchor);
    caretVisible_ = true;
    caretTimer_.start();
    update();
}

void CandidateWindow::hideCandidate() {
    caretTimer_.stop();
    hide();
}

void CandidateWindow::paintEvent(QPaintEvent* event) {
    Q_UNUSED(event)

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    const QRectF compositionPanel(1.5, 1.5, compositionWidth_ - 3.0,
                                  kCompositionHeight - 3.0);
    painter.setPen(QPen(QColor(26, 39, 34, 42), 1.0));
    painter.setBrush(QColor(255, 255, 255, 250));
    painter.drawRect(compositionPanel);

    const auto bodyFont = uiFont(10, QFont::DemiBold);
    painter.setFont(bodyFont);
    painter.setPen(QColor(30, 42, 37));
    const int pageIndicatorWidth = pageCount_ > 1 ? 54 : 0;
    const auto rawRect =
        QRect(14, 5,
              std::max(30, compositionWidth_ - 28 - pageIndicatorWidth), 24);
    const auto metrics = QFontMetrics(bodyFont);
    const int stagedWidth = metrics.horizontalAdvance(stagedText_);
    const int totalTextWidth =
        stagedWidth + metrics.horizontalAdvance(displayedRawInput_);
    const int caretOffset =
        stagedWidth +
        metrics.horizontalAdvance(
            displayedRawInput_.left(displayedCompositionCursor_));
    const int textOffset =
        std::max(0, std::min(caretOffset, totalTextWidth - rawRect.width()));

    painter.save();
    painter.setClipRect(rawRect);
    const int textLeft = rawRect.left() - textOffset;
    if (stagedText_.isEmpty() && rawInput_.isEmpty()) {
        painter.setPen(QColor(145, 155, 149));
        painter.drawText(rawRect, Qt::AlignLeft | Qt::AlignVCenter,
                         QStringLiteral("输入拼音"));
    } else {
        if (!stagedText_.isEmpty()) {
            painter.setPen(QColor(20, 95, 77));
            painter.drawText(QRect(textLeft, rawRect.top(), stagedWidth + 2,
                                   rawRect.height()),
                             Qt::AlignLeft | Qt::AlignVCenter, stagedText_);
        }
        if (!displayedRawInput_.isEmpty()) {
            int glyphX = textLeft + stagedWidth;
            for (int index = 0; index < displayedRawInput_.size(); ++index) {
                const bool isSyllableMarker =
                    syllableMarkerPositions_.contains(index);
                const bool isCutoffMarker = index == cutoffMarkerPosition_;
                if (isCutoffMarker) {
                    painter.setPen(QColor(190, 88, 42));
                } else if (isSyllableMarker) {
                    painter.setPen(QColor(26, 107, 88));
                } else {
                    painter.setPen(QColor(30, 42, 37));
                }

                const auto glyph =
                    QString(displayedRawInput_.at(index));
                const int glyphWidth = metrics.horizontalAdvance(glyph);
                painter.drawText(
                    QRect(glyphX, rawRect.top(), glyphWidth + 2,
                          rawRect.height()),
                    Qt::AlignLeft | Qt::AlignVCenter, glyph);
                glyphX += glyphWidth;
            }
        }
    }
    painter.restore();

    if (!displayedRawInput_.isEmpty() && caretVisible_) {
        const int caretX =
            std::clamp(rawRect.left() + caretOffset - textOffset,
                       rawRect.left(), rawRect.right());
        painter.fillRect(
            QRect(caretX, rawRect.top() + 4, 2, rawRect.height() - 8),
            QColor(26, 107, 88));
    }

    if (pageCount_ > 1) {
        painter.setFont(uiFont(8));
        painter.setPen(QColor(117, 128, 121));
        painter.drawText(
            QRect(compositionWidth_ - 54, 7, 44, 20),
            Qt::AlignRight | Qt::AlignVCenter,
            QStringLiteral("%1/%2").arg(page_ + 1).arg(pageCount_));
    }

    const QRectF candidatesPanel(
        1.5, kCandidatePanelTop + 1.5, width() - 3.0,
        kCandidatePanelHeight - 3.0);
    painter.setPen(QPen(QColor(26, 39, 34, 38), 1.0));
    painter.setBrush(QColor(255, 255, 255, 250));
    painter.drawRect(candidatesPanel);

    if (candidates_.isEmpty()) {
        painter.setFont(uiFont(9));
        painter.setPen(QColor(102, 113, 107));
        painter.drawText(QRect(14, kCandidatePanelTop + 15, width() - 28, 24),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         QStringLiteral("没有匹配候选，继续输入或按 Esc 清除"));
        return;
    }

    for (int index = 0; index < candidates_.size(); ++index) {
        const auto box = candidateRect(index);
        const bool selected = index == selectedIndex_;
        if (selected) {
            painter.setPen(QPen(QColor(26, 107, 88, 110), 1.0));
            painter.setBrush(QColor(228, 241, 235));
            painter.drawRect(QRectF(box).adjusted(0.5, 0.5, -0.5, -0.5));
        }

        painter.setFont(uiFont(8, selected ? QFont::DemiBold : QFont::Normal));
        painter.setPen(selected ? QColor(20, 95, 77) : QColor(133, 142, 136));
        painter.drawText(QRect(box.left() + 7, box.top() + 5, 16, 16),
                         Qt::AlignLeft | Qt::AlignVCenter, QString::number(index + 1));

        const auto candidateFont = uiFont(11, QFont::Normal);
        painter.setFont(candidateFont);
        painter.setPen(QColor(24, 36, 31));
        const auto candidateTextRect =
            QRect(box.left() + kCandidateTextLeft, box.top() + 3,
                  box.width() - kCandidateTextLeft -
                      kCandidateTextRightPadding,
                  22);
        painter.drawText(candidateTextRect, Qt::AlignLeft | Qt::AlignVCenter,
                         candidates_.at(index).definition.text);

        const int standardLevel =
            candidates_.at(index).definition.standardLevel;
        const bool isUserPhrase =
            candidates_.at(index).kind == CandidateKind::UserPhrase;
        const auto markerColor =
            isUserPhrase ? QColor(65, 83, 142)
                         : standardLevelColor(standardLevel);
        auto markerBackground = markerColor;
        markerBackground.setAlpha(selected ? 38 : 24);
        const QRectF markerRect(
            box.left() + box.width() - 21, box.top() + 27, 16, 12);
        painter.setPen(Qt::NoPen);
        painter.setBrush(markerBackground);
        painter.drawRect(markerRect);
        painter.setFont(uiFont(7, QFont::DemiBold));
        painter.setPen(markerColor);
        painter.drawText(markerRect, Qt::AlignCenter,
                         isUserPhrase ? QStringLiteral("词")
                                      : standardLevelMarker(standardLevel));
    }
}

QRect CandidateWindow::candidateRect(int index) const {
    int left = kHorizontalMargin;
    for (int current = 0; current < index; ++current) {
        left += candidateWidths_.value(current, kCandidateWidth) +
                kCandidateGap;
    }
    return QRect(left, kCandidatePanelTop + 6,
                 candidateWidths_.value(index, kCandidateWidth),
                 kCandidateHeight);
}

void CandidateWindow::applyNativeWindowStyles() {
    const auto window = reinterpret_cast<HWND>(winId());
    auto styles = GetWindowLongPtrW(window, GWL_EXSTYLE);
    styles |= WS_EX_NOACTIVATE;
    styles |= WS_EX_TOOLWINDOW;
    SetWindowLongPtrW(window, GWL_EXSTYLE, styles);
}

void CandidateWindow::placeAt(const QPoint& anchor) {
    const auto window = reinterpret_cast<HWND>(winId());
    POINT anchorPoint{anchor.x(), anchor.y()};
    const auto monitor =
        MonitorFromPoint(anchorPoint, MONITOR_DEFAULTTONEAREST);
    MONITORINFO monitorInfo{};
    monitorInfo.cbSize = sizeof(MONITORINFO);
    if (!GetMonitorInfoW(monitor, &monitorInfo)) {
        SetWindowPos(window, HWND_TOPMOST, anchor.x(), anchor.y(), 0, 0,
                     SWP_NOSIZE | SWP_NOACTIVATE);
        return;
    }

    RECT windowRect{};
    GetWindowRect(window, &windowRect);
    const int windowWidth =
        std::max(1, static_cast<int>(windowRect.right - windowRect.left));
    const int windowHeight =
        std::max(1, static_cast<int>(windowRect.bottom - windowRect.top));
    const auto& workArea = monitorInfo.rcWork;
    const int workLeft = static_cast<int>(workArea.left);
    const int workTop = static_cast<int>(workArea.top);
    const int workRight = static_cast<int>(workArea.right);
    const int workBottom = static_cast<int>(workArea.bottom);

    int x = std::clamp(anchor.x(), workLeft,
                       std::max(workLeft, workRight - windowWidth));
    int y = anchor.y();
    if (y + windowHeight > workBottom) {
        y = anchor.y() - windowHeight - 10;
    }
    y = std::clamp(y, workTop,
                   std::max(workTop, workBottom - windowHeight));

    SetWindowPos(window, HWND_TOPMOST, x, y, 0, 0,
                 SWP_NOSIZE | SWP_NOACTIVATE);
}

void CandidateWindow::revealWithoutActivation() {
    show();
    raise();

    const auto window = reinterpret_cast<HWND>(winId());
    SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

}  // namespace private_ime

