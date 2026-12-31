#pragma once

#include "core/Models.h"

#include <QTimer>
#include <QVector>
#include <QWidget>

class QLabel;
class QMouseEvent;

namespace private_ime {

class CandidateWindow : public QWidget {
    Q_OBJECT

public:
    explicit CandidateWindow(QWidget* parent = nullptr);
    ~CandidateWindow() override;

    void showCandidates(const QString& stagedText,
                        const QString& rawInput,
                        int compositionCursor,
                        const QVector<int>& syllableBoundaryOffsets,
                        int segmentationCutoff,
                        const QVector<RankedCandidate>& candidates,
                        int selectedIndex,
                        int page,
                        int pageCount,
                        bool chineseMode,
                        const QPoint& anchor);
    void showSuffixSuggestions(
        const QString& baseText,
        const QVector<SuffixSuggestion>& suggestions,
        int selectedIndex,
        int page,
        int pageCount,
        const QPoint& anchor);
    void hideCandidate();

signals:
    void suffixDismissRequested();

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;

private:
    void applyNativeWindowStyles();
    void placeAt(const QPoint& anchor);
    void revealWithoutActivation();
    void refreshDisplayMetrics();
    void refreshScoreTooltipMetrics();
    void updateHoverTooltip();
    void showScoreTooltip(const QString& text, const QRect& candidateBox);
    QString tooltipForCandidate(int index) const;
    QString tooltipForSuffix(int index) const;
    QRect candidateRect(int index) const;
    QRect suffixCandidateRect(int index) const;

    QString stagedText_;
    QString rawInput_;
    QVector<RankedCandidate> candidates_;
    QVector<int> candidateWidths_;
    QVector<SuffixSuggestion> suffixSuggestions_;
    QString suffixBaseText_;
    QVector<int> suffixCandidateWidths_;
    int selectedIndex_ = 0;
    int suffixSelectedIndex_ = -1;
    int page_ = 0;
    int pageCount_ = 1;
    int suffixPage_ = 0;
    int suffixPageCount_ = 1;
    int compositionWidth_ = 240;
    QSize requestedWindowSize_;
    QPoint lastAnchor_;
    QString displayedRawInput_;
    int displayedCompositionCursor_ = 0;
    QVector<int> syllableMarkerPositions_;
    int cutoffMarkerPosition_ = -1;
    bool chineseMode_ = true;
    bool suffixMode_ = false;
    bool caretVisible_ = true;
    int hoveredCandidate_ = -1;
    QPoint lastHoverCursorPosition_;
    QLabel* scoreTooltip_ = nullptr;
    QString lastScoreTooltipText_;
    QRect lastScoreTooltipCandidateBox_;
    QTimer caretTimer_;
    QTimer hoverTimer_;
};

}  // namespace private_ime

