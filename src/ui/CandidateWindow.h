#pragma once

#include "core/Models.h"

#include <QTimer>
#include <QVector>
#include <QWidget>

namespace private_ime {

class CandidateWindow : public QWidget {
    Q_OBJECT

public:
    explicit CandidateWindow(QWidget* parent = nullptr);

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
    void hideCandidate();

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void applyNativeWindowStyles();
    void placeAt(const QPoint& anchor);
    void revealWithoutActivation();
    QRect candidateRect(int index) const;

    QString stagedText_;
    QString rawInput_;
    QVector<RankedCandidate> candidates_;
    QVector<int> candidateWidths_;
    int selectedIndex_ = 0;
    int page_ = 0;
    int pageCount_ = 1;
    int compositionWidth_ = 240;
    QString displayedRawInput_;
    int displayedCompositionCursor_ = 0;
    QVector<int> syllableMarkerPositions_;
    int cutoffMarkerPosition_ = -1;
    bool chineseMode_ = true;
    bool caretVisible_ = true;
    QTimer caretTimer_;
};

}  // namespace private_ime

