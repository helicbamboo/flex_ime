#include "ui/CandidateWindow.h"

#include "ui/DisplayStability.h"

#include <QFontMetrics>
#include <QCursor>
#include <QDateTime>
#include <QGuiApplication>
#include <QLabel>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QSet>
#include <QStringList>

#include <windows.h>

#include <algorithm>
#include <map>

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
constexpr int kSuffixWindowHeight = kWindowHeight;
constexpr int kSuffixCandidateHeight = kCandidateHeight;
constexpr int kSuggestionSourceBadgeWidth = 18;

QFont uiFont(int pointSize = 10, QFont::Weight weight = QFont::Normal) {
    QFont font(QStringLiteral("Microsoft YaHei UI"));
    font.setPointSize(pointSize);
    font.setWeight(weight);
    return font;
}

const QFont& cachedUiFont(
    int pointSize = 10, QFont::Weight weight = QFont::Normal) {
    static std::map<int, QFont> fonts;
    const int key = pointSize * 1000 + static_cast<int>(weight);
    const auto iterator = fonts.find(key);
    if (iterator != fonts.end()) {
        return iterator->second;
    }
    return fonts.emplace(key, uiFont(pointSize, weight)).first->second;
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

QString signedScore(double value) {
    if (std::abs(value) < 0.05) {
        value = 0.0;
    }
    return QStringLiteral("%1%2")
        .arg(value >= 0.0 ? QStringLiteral("+") : QString())
        .arg(value, 0, 'f', 1);
}

QString presentationBandName(const RankedCandidate& candidate) {
    if (candidate.isCompletion) {
        return QStringLiteral("用户词组向后补全");
    }
    if (candidate.kind == CandidateKind::UserPhrase) {
        return QStringLiteral("用户词组");
    }
    switch (candidate.definition.standardLevel) {
    case 1:
        return QStringLiteral("一级规范字");
    case 2:
        return QStringLiteral("二级规范字");
    case 3:
        return QStringLiteral("三级规范字");
    default:
        return QStringLiteral("扩展、表外或异体字");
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

    hoverTimer_.setInterval(80);
    connect(&hoverTimer_, &QTimer::timeout, this,
            [this] { updateHoverTooltip(); });

    scoreTooltip_ = new QLabel(
        nullptr,
        Qt::ToolTip | Qt::FramelessWindowHint |
            Qt::WindowStaysOnTopHint |
            Qt::WindowDoesNotAcceptFocus);
    scoreTooltip_->setAttribute(Qt::WA_ShowWithoutActivating);
    scoreTooltip_->setAttribute(Qt::WA_TransparentForMouseEvents);
    scoreTooltip_->setFocusPolicy(Qt::NoFocus);
    scoreTooltip_->setTextFormat(Qt::PlainText);
    scoreTooltip_->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    scoreTooltip_->setFont(cachedUiFont(9));
    scoreTooltip_->setStyleSheet(QStringLiteral(
        "QLabel {"
        " background-color: #ffffff;"
        " color: #1e2a25;"
        " border: 1px solid #9aa39e;"
        " padding: 8px;"
        "}"));

    new DisplayStability(
        this, [this] { refreshDisplayMetrics(); }, true);
    new DisplayStability(
        scoreTooltip_,
        [this] { refreshScoreTooltipMetrics(); }, false);
}

CandidateWindow::~CandidateWindow() {
    delete scoreTooltip_;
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
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    suffixMode_ = false;
    suffixSuggestions_.clear();
    suffixBaseText_.clear();
    suffixSelectedIndex_ = -1;
    suffixCandidateWidths_.clear();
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
    hoveredCandidate_ = -1;
    lastHoverCursorPosition_ = QCursor::pos();
    scoreTooltip_->hide();

    const auto& candidateFont = cachedUiFont(11, QFont::Normal);
    const auto candidateMetrics = QFontMetrics(candidateFont);
    const auto& scoreFont = cachedUiFont(7, QFont::Normal);
    const auto scoreMetrics = QFontMetrics(scoreFont);
    candidateWidths_.clear();
    candidateWidths_.reserve(candidateCount);
    int rowWidth = kHorizontalMargin * 2;
    for (const auto& candidate : candidates_) {
        const int textWidth =
            kCandidateTextLeft +
            candidateMetrics.horizontalAdvance(candidate.definition.text) +
            kCandidateTextRightPadding;
        const int scoreWidth =
            7 + scoreMetrics.horizontalAdvance(
                    QString::number(
                        candidate.breakdown.totalScore, 'f', 1)) +
            8 + 21;
        const int candidateWidth = std::max(textWidth, scoreWidth);
        candidateWidths_.append(candidateWidth);
        rowWidth += candidateWidth;
    }
    if (candidateCount > 1) {
        rowWidth += (candidateCount - 1) * kCandidateGap;
    }

    const int width = std::max(380, rowWidth);
    const auto compositionMetrics =
        QFontMetrics(cachedUiFont(10, QFont::DemiBold));
    const int pageIndicatorWidth = pageCount_ > 1 ? 54 : 0;
    const int compositionTextWidth =
        compositionMetrics.horizontalAdvance(stagedText_) +
        compositionMetrics.horizontalAdvance(displayedRawInput_);
    compositionWidth_ = std::clamp(
        28 + compositionTextWidth + pageIndicatorWidth, 220, width);
    requestedWindowSize_ = QSize(width, kWindowHeight);
    lastAnchor_ = anchor;
    setFixedSize(requestedWindowSize_);
    enforceNativeWindowLogicalSize(this, requestedWindowSize_);
    revealWithoutActivation();
    placeAt(anchor);
    caretVisible_ = true;
    caretTimer_.start();
    hoverTimer_.start();
    update();
}

void CandidateWindow::showSuffixSuggestions(
    const QString& baseText,
    const QVector<SuffixSuggestion>& suggestions,
    int selectedIndex,
    int page,
    int pageCount,
    const QPoint& anchor) {
    setAttribute(Qt::WA_TransparentForMouseEvents, false);
    suffixMode_ = true;
    suffixBaseText_ = baseText;
    suffixSuggestions_ = suggestions;
    suffixPage_ = page;
    suffixPageCount_ = std::max(1, pageCount);
    suffixSelectedIndex_ = std::clamp(
        selectedIndex, -1,
        std::max(-1, static_cast<int>(suffixSuggestions_.size()) - 1));
    stagedText_.clear();
    rawInput_.clear();
    displayedRawInput_.clear();
    candidates_.clear();
    candidateWidths_.clear();
    hoveredCandidate_ = -1;
    lastHoverCursorPosition_ = QCursor::pos();
    scoreTooltip_->hide();

    const auto& candidateFont = cachedUiFont(11, QFont::Normal);
    const auto candidateMetrics = QFontMetrics(candidateFont);
    const auto scoreMetrics =
        QFontMetrics(cachedUiFont(7, QFont::Normal));
    suffixCandidateWidths_.clear();
    suffixCandidateWidths_.reserve(
        static_cast<int>(suffixSuggestions_.size()));
    int width = kHorizontalMargin * 2;
    for (const auto& suggestion : suffixSuggestions_) {
        const int textWidth =
            kCandidateTextLeft +
            candidateMetrics.horizontalAdvance(suggestion.suffix) +
            kCandidateTextRightPadding + kSuggestionSourceBadgeWidth;
        const int scoreWidth =
            7 + scoreMetrics.horizontalAdvance(
                    QString::number(suggestion.score, 'f', 1)) +
            8 + 21;
        const int itemWidth = std::max(72, std::max(textWidth, scoreWidth));
        suffixCandidateWidths_.append(itemWidth);
        if (suffixCandidateWidths_.size() > 1) {
            width += kCandidateGap;
        }
        width += itemWidth;
    }
    if (suffixPageCount_ > 1) {
        width += 54;
    }

    width = std::max(240, width);
    requestedWindowSize_ = QSize(width, kSuffixWindowHeight);
    lastAnchor_ = anchor;
    setFixedSize(requestedWindowSize_);
    enforceNativeWindowLogicalSize(this, requestedWindowSize_);
    revealWithoutActivation();
    placeAt(anchor);
    caretTimer_.stop();
    hoverTimer_.start();
    update();
}

void CandidateWindow::hideCandidate() {
    caretTimer_.stop();
    hoverTimer_.stop();
    hoveredCandidate_ = -1;
    scoreTooltip_->hide();
    hide();
}

void CandidateWindow::paintEvent(QPaintEvent* event) {
    Q_UNUSED(event)

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    if (suffixMode_) {
        const QRectF suffixPanel(
            1.5, kCandidatePanelTop + 1.5,
            width() - 3.0, kCandidatePanelHeight - 3.0);
        painter.setPen(QPen(QColor(26, 39, 34, 42), 1.0));
        painter.setBrush(QColor(255, 255, 255, 250));
        painter.drawRect(suffixPanel);

        for (int index = 0; index < suffixSuggestions_.size(); ++index) {
            const auto box = suffixCandidateRect(index);
            const bool selected = index == suffixSelectedIndex_;
            if (selected) {
                painter.setPen(QPen(QColor(26, 107, 88, 110), 1.0));
                painter.setBrush(QColor(228, 241, 235));
                painter.drawRect(
                    QRectF(box).adjusted(0.5, 0.5, -0.5, -0.5));
            }

            painter.setFont(cachedUiFont(8, QFont::Normal));
            painter.setPen(selected ? QColor(20, 95, 77)
                                    : QColor(133, 142, 136));
            painter.drawText(
                QRect(box.left() + 7, box.top() + 4, 16, 14),
                Qt::AlignLeft | Qt::AlignVCenter,
                QString::number(index + 1));

            painter.setFont(cachedUiFont(11, QFont::Normal));
            painter.setPen(QColor(24, 36, 31));
            painter.drawText(
                QRect(box.left() + kCandidateTextLeft, box.top() + 2,
                      box.width() - kCandidateTextLeft - 8 -
                          kSuggestionSourceBadgeWidth,
                      21),
                Qt::AlignLeft | Qt::AlignVCenter,
                suffixSuggestions_.at(index).suffix);

            const bool isContinuation =
                suffixSuggestions_.at(index).kind ==
                SuggestionKind::Continuation;
            const QRect sourceBadgeRect(
                box.right() - kSuggestionSourceBadgeWidth - 4,
                box.top() + 4, kSuggestionSourceBadgeWidth - 2, 13);
            auto sourceBadgeColor =
                isContinuation ? QColor(154, 91, 43)
                               : QColor(65, 83, 142);
            sourceBadgeColor.setAlpha(28);
            painter.setPen(Qt::NoPen);
            painter.setBrush(sourceBadgeColor);
            painter.drawRect(sourceBadgeRect);
            painter.setFont(cachedUiFont(7, QFont::DemiBold));
            painter.setPen(isContinuation ? QColor(138, 75, 33)
                                          : QColor(65, 83, 142));
            painter.drawText(
                sourceBadgeRect, Qt::AlignCenter,
                isContinuation ? QStringLiteral("续")
                               : QStringLiteral("后"));

            painter.setFont(cachedUiFont(7, QFont::Normal));
            painter.setPen(selected ? QColor(75, 103, 90)
                                    : QColor(132, 141, 135));
            painter.drawText(
                QRect(box.left() + 7, box.top() + 23,
                      box.width() - 14, 13),
                Qt::AlignLeft | Qt::AlignVCenter,
                QString::number(
                    suffixSuggestions_.at(index).score, 'f', 1));
        }

        if (suffixPageCount_ > 1) {
            const int separatorX = width() - 50;
            painter.setPen(QPen(QColor(45, 57, 51, 34), 1.0));
            painter.drawLine(
                separatorX, kCandidatePanelTop + 8,
                separatorX,
                kCandidatePanelTop + kCandidatePanelHeight - 8);
            painter.setFont(cachedUiFont(8));
            painter.setPen(QColor(117, 128, 121));
            painter.drawText(
                QRect(width() - 46, kCandidatePanelTop + 8, 38,
                      kCandidatePanelHeight - 16),
                Qt::AlignRight | Qt::AlignVCenter,
                QStringLiteral("%1/%2")
                    .arg(suffixPage_ + 1)
                    .arg(suffixPageCount_));
        }
        return;
    }

    const QRectF compositionPanel(1.5, 1.5, compositionWidth_ - 3.0,
                                  kCompositionHeight - 3.0);
    painter.setPen(QPen(QColor(26, 39, 34, 42), 1.0));
    painter.setBrush(QColor(255, 255, 255, 250));
    painter.drawRect(compositionPanel);

    const auto& bodyFont = cachedUiFont(10, QFont::DemiBold);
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
        painter.setFont(cachedUiFont(8));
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
        painter.setFont(cachedUiFont(9));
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

        painter.setFont(cachedUiFont(
            8, selected ? QFont::DemiBold : QFont::Normal));
        painter.setPen(selected ? QColor(20, 95, 77) : QColor(133, 142, 136));
        painter.drawText(QRect(box.left() + 7, box.top() + 5, 16, 16),
                         Qt::AlignLeft | Qt::AlignVCenter, QString::number(index + 1));

        const auto& candidateFont = cachedUiFont(11, QFont::Normal);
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
        const bool isCompletion =
            candidates_.at(index).isCompletion;
        const auto markerColor =
            isCompletion ? QColor(154, 91, 43)
                         : (isUserPhrase
                                ? QColor(65, 83, 142)
                                : standardLevelColor(standardLevel));
        auto markerBackground = markerColor;
        markerBackground.setAlpha(selected ? 38 : 24);
        const QRectF markerRect(
            box.left() + box.width() - 21, box.top() + 27, 16, 12);
        painter.setPen(Qt::NoPen);
        painter.setBrush(markerBackground);
        painter.drawRect(markerRect);
        painter.setFont(cachedUiFont(7, QFont::DemiBold));
        painter.setPen(markerColor);
        painter.drawText(markerRect, Qt::AlignCenter,
                         isCompletion
                             ? QStringLiteral("补")
                             : (isUserPhrase
                                    ? QStringLiteral("词")
                                    : standardLevelMarker(standardLevel)));

        const auto& scoreFont = cachedUiFont(7, QFont::Normal);
        painter.setFont(scoreFont);
        painter.setPen(selected ? QColor(75, 103, 90)
                                : QColor(132, 141, 135));
        painter.drawText(
            QRect(box.left() + 7, box.top() + 25,
                  box.width() - 32, 14),
            Qt::AlignLeft | Qt::AlignVCenter,
            QString::number(
                candidates_.at(index).breakdown.totalScore, 'f', 1));
    }
}

void CandidateWindow::mousePressEvent(QMouseEvent* event) {
    if (suffixMode_) {
        emit suffixDismissRequested();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void CandidateWindow::updateHoverTooltip() {
    if (!isVisible()) {
        return;
    }

    const auto cursorPosition = QCursor::pos();
    if (cursorPosition == lastHoverCursorPosition_) {
        return;
    }
    lastHoverCursorPosition_ = cursorPosition;
    const auto localPosition = mapFromGlobal(cursorPosition);
    int hoveredIndex = -1;
    const int itemCount =
        suffixMode_ ? static_cast<int>(suffixSuggestions_.size())
                    : static_cast<int>(candidates_.size());
    for (int index = 0; index < itemCount; ++index) {
        const auto itemRect =
            suffixMode_ ? suffixCandidateRect(index)
                        : candidateRect(index);
        if (itemRect.contains(localPosition)) {
            hoveredIndex = index;
            break;
        }
    }

    if (hoveredIndex == hoveredCandidate_) {
        return;
    }

    hoveredCandidate_ = hoveredIndex;
    if (hoveredIndex < 0) {
        scoreTooltip_->hide();
        return;
    }

    if (suffixMode_) {
        showScoreTooltip(tooltipForSuffix(hoveredIndex),
                         suffixCandidateRect(hoveredIndex));
    } else {
        showScoreTooltip(tooltipForCandidate(hoveredIndex),
                         candidateRect(hoveredIndex));
    }
}

void CandidateWindow::showScoreTooltip(const QString& text,
                                       const QRect& candidateBox) {
    lastScoreTooltipText_ = text;
    lastScoreTooltipCandidateBox_ = candidateBox;
    scoreTooltip_->setFont(cachedUiFont(9));
    scoreTooltip_->setText(text);
    scoreTooltip_->ensurePolished();
    scoreTooltip_->adjustSize();
    enforceNativeWindowLogicalSize(scoreTooltip_, scoreTooltip_->size());

    const auto globalBox =
        QRect(mapToGlobal(candidateBox.topLeft()), candidateBox.size());
    auto* screen = QGuiApplication::screenAt(globalBox.center());
    if (screen == nullptr) {
        screen = QGuiApplication::primaryScreen();
    }
    if (screen == nullptr) {
        scoreTooltip_->move(globalBox.left(),
                            globalBox.bottom() + 8);
        scoreTooltip_->show();
        return;
    }

    const auto available = screen->availableGeometry();
    const auto tooltipSize = scoreTooltip_->size();
    constexpr int kGap = 8;

    int x = globalBox.left();
    int y = globalBox.bottom() + 1 + kGap;
    const bool fitsBelow =
        y + tooltipSize.height() - 1 <= available.bottom();
    if (!fitsBelow) {
        const int aboveY =
            globalBox.top() - kGap - tooltipSize.height();
        const bool fitsAbove = aboveY >= available.top();
        if (fitsAbove) {
            y = aboveY;
        } else {
            const int rightX =
                globalBox.right() + 1 + kGap;
            const int leftX =
                globalBox.left() - kGap - tooltipSize.width();
            const bool fitsRight =
                rightX + tooltipSize.width() - 1 <=
                available.right();
            const bool fitsLeft = leftX >= available.left();
            if (fitsRight) {
                x = rightX;
                y = globalBox.top();
            } else if (fitsLeft) {
                x = leftX;
                y = globalBox.top();
            } else {
                y = aboveY;
            }
        }
    }

    x = std::clamp(x, available.left(),
                   std::max(available.left(),
                            available.right() -
                                tooltipSize.width() + 1));
    y = std::clamp(y, available.top(),
                   std::max(available.top(),
                            available.bottom() -
                                tooltipSize.height() + 1));
    scoreTooltip_->move(x, y);
    scoreTooltip_->show();
}

void CandidateWindow::refreshDisplayMetrics() {
    if (!isVisible() || !requestedWindowSize_.isValid()) {
        return;
    }

    setFixedSize(requestedWindowSize_);
    enforceNativeWindowLogicalSize(this, requestedWindowSize_);
    placeAt(lastAnchor_);
    update();
}

void CandidateWindow::refreshScoreTooltipMetrics() {
    if (scoreTooltip_ == nullptr || !scoreTooltip_->isVisible() ||
        lastScoreTooltipText_.isEmpty()) {
        return;
    }
    showScoreTooltip(lastScoreTooltipText_,
                     lastScoreTooltipCandidateBox_);
}

QString CandidateWindow::tooltipForCandidate(int index) const {
    if (index < 0 || index >= candidates_.size()) {
        return {};
    }

    const auto& candidate = candidates_.at(index);
    const auto& breakdown = candidate.breakdown;
    const auto selectionCountDetails =
        [](int effectiveCount, int rawCount, int offset) {
            if (offset == 0) {
                return QStringLiteral("%1 次").arg(effectiveCount);
            }
            const auto offsetText =
                offset > 0 ? QStringLiteral("+%1").arg(offset)
                           : QString::number(offset);
            return QStringLiteral("%1 次（原始 %2，偏移 %3）")
                .arg(effectiveCount)
                .arg(rawCount)
                .arg(offsetText);
        };
    QStringList lines;
    lines.append(QStringLiteral("候选：%1").arg(candidate.definition.text));
    lines.append(QStringLiteral("总分：%1")
                     .arg(breakdown.totalScore, 0, 'f', 1));
    lines.append(QString());
    lines.append(QStringLiteral("用户学习分：%1")
                     .arg(breakdown.userScore, 0, 'f', 1));
    lines.append(QStringLiteral("  基础优先级：%1")
                     .arg(signedScore(breakdown.basePriority)));
    lines.append(QStringLiteral("  全局长期：%1 → %2")
                     .arg(selectionCountDetails(
                         breakdown.globalSelectionCount,
                         breakdown.globalRawSelectionCount,
                         breakdown.globalSelectionOffset))
                     .arg(signedScore(breakdown.globalSelectionScore)));
    lines.append(QStringLiteral("  路径长期：%1 → %2")
                     .arg(selectionCountDetails(
                         breakdown.routeSelectionCount,
                         breakdown.routeRawSelectionCount,
                         breakdown.routeSelectionOffset))
                     .arg(signedScore(breakdown.routeSelectionScore)));
    lines.append(QStringLiteral("  全局短期：%1 → %2")
                     .arg(breakdown.globalRecentUsage, 0, 'f', 3)
                     .arg(signedScore(breakdown.globalRecentScore)));
    lines.append(QStringLiteral("  路径短期：%1 → %2")
                     .arg(breakdown.routeRecentUsage, 0, 'f', 3)
                     .arg(signedScore(breakdown.routeRecentScore)));
    lines.append(QString());
    lines.append(QStringLiteral("匹配偏置：%1")
                     .arg(signedScore(breakdown.matchBias)));
    lines.append(QStringLiteral("  切到输入末尾：%1")
                     .arg(signedScore(breakdown.cutAtInputEndBonus)));
    lines.append(QStringLiteral("  未消耗尾部：%1 个字符 → %2")
                     .arg(breakdown.trailingInputLength)
                     .arg(signedScore(breakdown.trailingInputPenalty)));
    lines.append(QStringLiteral("  完整组合加分：%1")
                     .arg(signedScore(
                         breakdown.completeCompositionBonus)));
    lines.append(QStringLiteral("  已消耗长度：%1 个字符 → %2")
                     .arg(candidate.consumedRawLength)
                     .arg(signedScore(
                         breakdown.consumedCharacterBonus)));
    lines.append(QStringLiteral("  完整音节：%1 个 → %2")
                     .arg(candidate.completedSyllableCount)
                     .arg(signedScore(
                         breakdown.completedSyllableBonus)));
    lines.append(QStringLiteral("  缺失字母：%1 个 → %2")
                     .arg(candidate.missingLetterCount)
                     .arg(signedScore(
                         breakdown.missingLetterPenalty)));
    lines.append(QStringLiteral("  额外音节：%1 个 → %2")
                     .arg(std::max(0, candidate.syllableCount - 1))
                     .arg(signedScore(
                         breakdown.additionalSyllablePenalty)));
    if (candidate.isCompletion) {
        lines.append(QStringLiteral("  补出音节：%1 个 → %2")
                         .arg(breakdown.completionSyllableCount)
                         .arg(signedScore(
                             breakdown.completionSyllablePenalty)));
        lines.append(QStringLiteral("  补出字母：%1 个 → %2")
                         .arg(breakdown.completionLetterCount)
                         .arg(signedScore(
                             breakdown.completionLetterPenalty)));
        lines.append(QStringLiteral("  补全固定惩罚：%1")
                         .arg(signedScore(
                             breakdown.completionFixedPenalty)));
    }
    lines.append(QStringLiteral("  展示层级：%1 → %2")
                     .arg(presentationBandName(candidate))
                     .arg(signedScore(
                         breakdown.presentationBandPenalty)));
    return lines.join(QLatin1Char('\n'));
}

QString CandidateWindow::tooltipForSuffix(int index) const {
    if (index < 0 || index >= suffixSuggestions_.size()) {
        return {};
    }

    const auto& suggestion = suffixSuggestions_.at(index);
    QStringList lines;
    if (suggestion.kind == SuggestionKind::Continuation) {
        lines.append(QStringLiteral("续写：%1").arg(suggestion.suffix));
        lines.append(QStringLiteral("前词：%1").arg(suggestion.fromText));
        lines.append(QStringLiteral("总分：%1")
                         .arg(suggestion.score, 0, 'f', 1));
        lines.append(QStringLiteral("配对长期：%1 次")
                         .arg(suggestion.selectionCount));
        lines.append(QStringLiteral("配对短期：%1")
                         .arg(suggestion.recentUsage, 0, 'f', 3));
        if (suggestion.lastSelectedMs > 0) {
            lines.append(
                QStringLiteral("最近使用：%1")
                    .arg(QDateTime::fromMSecsSinceEpoch(
                             suggestion.lastSelectedMs)
                             .toString(QStringLiteral("MM-dd HH:mm:ss"))));
        }
        return lines.join(QLatin1Char('\n'));
    }

    lines.append(QStringLiteral("后缀：%1").arg(suggestion.suffix));
    lines.append(
        QStringLiteral("完整词组：%1").arg(suggestion.phraseText));
    lines.append(
        QStringLiteral("词组拼音：%1").arg(suggestion.pinyin));
    lines.append(QStringLiteral("总分：%1")
                     .arg(suggestion.score, 0, 'f', 1));
    lines.append(QStringLiteral("基础优先级：%1")
                     .arg(signedScore(suggestion.basePriority)));
    lines.append(QStringLiteral("词组长期：%1 次")
                     .arg(suggestion.selectionCount));
    lines.append(QStringLiteral("词组短期：%1")
                     .arg(suggestion.recentUsage, 0, 'f', 3));
    if (suggestion.lastSelectedMs > 0) {
        lines.append(
            QStringLiteral("最近使用：%1")
                .arg(QDateTime::fromMSecsSinceEpoch(
                         suggestion.lastSelectedMs)
                         .toString(QStringLiteral("MM-dd HH:mm:ss"))));
    }
    lines.append(QStringLiteral("前文：%1").arg(suffixBaseText_));
    return lines.join(QLatin1Char('\n'));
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

QRect CandidateWindow::suffixCandidateRect(int index) const {
    int left = kHorizontalMargin;
    for (int current = 0; current < index; ++current) {
        left += suffixCandidateWidths_.value(current, 72) +
                kCandidateGap;
    }
    return QRect(left, kCandidatePanelTop + 6,
                 suffixCandidateWidths_.value(index, 72),
                 kSuffixCandidateHeight);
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
    if (isVisible()) {
        return;
    }

    show();
    raise();
    const auto window = reinterpret_cast<HWND>(winId());
    SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

}  // namespace private_ime

