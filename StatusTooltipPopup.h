#pragma once

#include "ServerModel.h"
#include <QPoint>
#include <QRect>
#include <QWidget>

class QLabel;
class QPaintEvent;

class StatusTooltipPopup : public QWidget {
    Q_OBJECT

public:
    explicit StatusTooltipPopup(QWidget* parent = nullptr);

    void setPinnedStyle(bool pinned);
    void showConnectedToRect(const ServerInfo& info, const QRect& globalCellRect, bool pinned);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    enum class PointerSide {
        None,
        Left,
        Right,
        Top,
        Bottom
    };

    void setMouseInteractive(bool interactive);

    QLabel* m_label = nullptr;
    PointerSide m_pointerSide = PointerSide::None;
    QPoint m_pointerAnchor;
    bool m_pinned = false;
};