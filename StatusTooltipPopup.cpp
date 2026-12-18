#include "StatusTooltipPopup.h"

#include <QApplication>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPolygonF>
#include <QScreen>
#include <QString>
#include <QVBoxLayout>
#include <algorithm>

StatusTooltipPopup::StatusTooltipPopup(QWidget* parent)
    : QWidget(parent, Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput) {
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_TransparentForMouseEvents, true);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 16, 20, 16);
    layout->setSpacing(6);

    m_label = new QLabel(this);
    m_label->setTextFormat(Qt::PlainText);
    m_label->setTextInteractionFlags(Qt::NoTextInteraction);
    m_label->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    m_label->setStyleSheet(
        "QLabel {"
        "  color: #f3f4f6;"
        "  font-family: monospace;"
        "  font-size: 11px;"
        "  background: transparent;"
        "}"
    );
    layout->addWidget(m_label);
}

void StatusTooltipPopup::setMouseInteractive(bool interactive) {
    const bool transparent = !interactive;
    if (testAttribute(Qt::WA_TransparentForMouseEvents) == transparent &&
        windowFlags().testFlag(Qt::WindowTransparentForInput) == transparent) {
        return;
    }

    const bool wasVisible = isVisible();
    setAttribute(Qt::WA_TransparentForMouseEvents, transparent);
    m_label->setAttribute(Qt::WA_TransparentForMouseEvents, transparent);
    m_label->setTextInteractionFlags(interactive ? Qt::TextSelectableByMouse : Qt::NoTextInteraction);
    setWindowFlag(Qt::WindowTransparentForInput, transparent);

    if (wasVisible) {
        show();
        raise();
    }
}

void StatusTooltipPopup::setPinnedStyle(bool pinned) {
    m_pinned = pinned;
    setMouseInteractive(pinned);
    update();
}

void StatusTooltipPopup::showConnectedToRect(const ServerInfo& info, const QRect& globalCellRect, bool pinned) {
    m_pinned = pinned;
    setMouseInteractive(pinned);

    QString text;
    text += QString("Server: %1 (%2:%3)%4\n")
                .arg(
                    QString::fromStdString(info.name),
                    QString::fromStdString(info.hostname),
                    QString::number(info.port),
                    m_pinned ? QStringLiteral("  [PINNED - Esc or toggle to unpin]") : QString()
                );
    text += QString("UUID:   %1\n").arg(QString::fromStdString(info.uuid.empty() ? std::string("N/A") : info.uuid));
    text += QString("Serial: %1\n").arg(QString::fromStdString(info.serial.empty() ? std::string("N/A") : info.serial));
    text += QString("Drives -> Wiping: %1 | Ready OK: %2 | Ready Failed: %3\n")
                .arg(info.drivesWiping)
                .arg(info.drivesReadySucceeded)
                .arg(info.drivesReadyFailed);
    text += QString("------------------------------------------------------------\n");
    for (const DriveEntry& d : info.drives) {
        text += QString("%1 | %2 | %3 | SN: %4 | %5\n")
                    .arg(QString::fromStdString(d.bay), -7)
                    .arg(QString::fromStdString(d.size), 7)
                    .arg(QString::fromStdString(d.model), -22)
                    .arg(QString::fromStdString(d.serial))
                    .arg(QString::fromStdString(d.status));
    }
    if (!text.isEmpty() && text.endsWith('\n')) {
        text.chop(1);
    }

    m_label->setText(text);
    adjustSize();

    const int pointerLen = 14;
    const int gap = 4;
    const QSize popupSize = size();

    QScreen* screen = QApplication::screenAt(globalCellRect.center());
    if (!screen) {
        screen = QApplication::primaryScreen();
    }
    const QRect avail = screen ? screen->availableGeometry() : QRect(0, 0, 1920, 1080);

    m_pointerSide = PointerSide::None;
    QPoint topLeft;

    if (globalCellRect.right() + gap + pointerLen + popupSize.width() <= avail.right()) {
        m_pointerSide = PointerSide::Left;
        topLeft.setX(globalCellRect.right() + gap);
        const int desiredY = globalCellRect.center().y() - popupSize.height() / 2;
        topLeft.setY(std::clamp(desiredY, avail.top() + 4, avail.bottom() - popupSize.height() - 4));
        m_pointerAnchor = QPoint(0, std::clamp(globalCellRect.center().y() - topLeft.y(), 18, popupSize.height() - 18));
    } else if (globalCellRect.left() - gap - pointerLen - popupSize.width() >= avail.left()) {
        m_pointerSide = PointerSide::Right;
        topLeft.setX(globalCellRect.left() - gap - popupSize.width());
        const int desiredY = globalCellRect.center().y() - popupSize.height() / 2;
        topLeft.setY(std::clamp(desiredY, avail.top() + 4, avail.bottom() - popupSize.height() - 4));
        m_pointerAnchor = QPoint(popupSize.width() - 1, std::clamp(globalCellRect.center().y() - topLeft.y(), 18, popupSize.height() - 18));
    } else if (globalCellRect.bottom() + gap + pointerLen + popupSize.height() <= avail.bottom()) {
        m_pointerSide = PointerSide::Top;
        const int desiredX = globalCellRect.center().x() - popupSize.width() / 2;
        topLeft.setX(std::clamp(desiredX, avail.left() + 4, avail.right() - popupSize.width() - 4));
        topLeft.setY(globalCellRect.bottom() + gap);
        m_pointerAnchor = QPoint(std::clamp(globalCellRect.center().x() - topLeft.x(), 24, popupSize.width() - 24), 0);
    } else {
        m_pointerSide = PointerSide::Bottom;
        const int desiredX = globalCellRect.center().x() - popupSize.width() / 2;
        topLeft.setX(std::clamp(desiredX, avail.left() + 4, avail.right() - popupSize.width() - 4));
        topLeft.setY(globalCellRect.top() - gap - popupSize.height());
        m_pointerAnchor = QPoint(std::clamp(globalCellRect.center().x() - topLeft.x(), 24, popupSize.width() - 24), popupSize.height() - 1);
    }

    move(topLeft);
    update();
    show();
    raise();
}

void StatusTooltipPopup::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const int stem = 12;
    QRectF cardRect = rect().adjusted(1, 1, -1, -1);

    if (m_pointerSide == PointerSide::Left) {
        cardRect.adjust(stem, 0, 0, 0);
    } else if (m_pointerSide == PointerSide::Right) {
        cardRect.adjust(0, 0, -stem, 0);
    } else if (m_pointerSide == PointerSide::Top) {
        cardRect.adjust(0, stem, 0, 0);
    } else if (m_pointerSide == PointerSide::Bottom) {
        cardRect.adjust(0, 0, 0, -stem);
    }

    QPainterPath path;
    path.addRoundedRect(cardRect, 6.0, 6.0);

    const int halfBase = 8;
    if (m_pointerSide == PointerSide::Left) {
        const double py = std::clamp<double>(m_pointerAnchor.y(), cardRect.top() + halfBase + 4, cardRect.bottom() - halfBase - 4);
        QPolygonF tip;
        tip << QPointF(1.0, py)
            << QPointF(cardRect.left(), py - halfBase)
            << QPointF(cardRect.left(), py + halfBase);
        path.addPolygon(tip);
    } else if (m_pointerSide == PointerSide::Right) {
        const double py = std::clamp<double>(m_pointerAnchor.y(), cardRect.top() + halfBase + 4, cardRect.bottom() - halfBase - 4);
        QPolygonF tip;
        tip << QPointF(width() - 2.0, py)
            << QPointF(cardRect.right(), py - halfBase)
            << QPointF(cardRect.right(), py + halfBase);
        path.addPolygon(tip);
    } else if (m_pointerSide == PointerSide::Top) {
        const double px = std::clamp<double>(m_pointerAnchor.x(), cardRect.left() + halfBase + 4, cardRect.right() - halfBase - 4);
        QPolygonF tip;
        tip << QPointF(px, 1.0)
            << QPointF(px - halfBase, cardRect.top())
            << QPointF(px + halfBase, cardRect.top());
        path.addPolygon(tip);
    } else if (m_pointerSide == PointerSide::Bottom) {
        const double px = std::clamp<double>(m_pointerAnchor.x(), cardRect.left() + halfBase + 4, cardRect.right() - halfBase - 4);
        QPolygonF tip;
        tip << QPointF(px, height() - 2.0)
            << QPointF(px - halfBase, cardRect.bottom())
            << QPointF(px + halfBase, cardRect.bottom());
        path.addPolygon(tip);
    }

    const QColor borderCol = m_pinned ? QColor("#f59e0b") : QColor("#60a5fa");
    painter.setPen(QPen(borderCol, m_pinned ? 2.0 : 1.5));
    painter.setBrush(QColor("#111827"));
    painter.drawPath(path);
}