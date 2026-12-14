#include "ServerCell.h"

#include <QEnterEvent>
#include <QEvent>
#include <QMouseEvent>
#include <QPoint>
#include <Qt>

ServerCell::ServerCell(const ServerInfo& server, QWidget* parent)
    : QLabel(parent),
      m_info(server),
      m_swapBg(QColor(styleForState(ServerState::Swap).bg)) {
    setAlignment(Qt::AlignCenter);
    setMinimumSize(90, 56);
    setCursor(Qt::PointingHandCursor);
    applyStyle();
}

void ServerCell::setSelected(bool selected) {
    if (m_selected != selected) {
        m_selected = selected;
        applyStyle();
    }
}

void ServerCell::setSwapBgColor(const QColor& color) {
    if (m_info.state == ServerState::Swap) {
        m_swapBg = color;
        applyStyle();
    }
}

void ServerCell::updateInfo(const ServerInfo& newInfo) {
    m_info = newInfo;
    if (m_info.state == ServerState::Swap && !m_swapBg.isValid()) {
        m_swapBg = QColor(styleForState(ServerState::Swap).bg);
    }
    applyStyle();
    emit statusChanged(serverName());
}

QRect ServerCell::globalCellRect() const {
    return QRect(mapToGlobal(QPoint(0, 0)), size());
}

void ServerCell::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        emit selected(serverName());
    }
    QLabel::mousePressEvent(event);
}

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
void ServerCell::enterEvent(QEnterEvent* event) {
#else
void ServerCell::enterEvent(QEvent* event) {
#endif
    emit hovered(serverName(), globalCellRect());
    QLabel::enterEvent(event);
}

void ServerCell::leaveEvent(QEvent* event) {
    emit hoverLeft(serverName());
    QLabel::leaveEvent(event);
}

void ServerCell::applyStyle() {
    QString bgHex;
    QString fgHex;

    if (m_info.state == ServerState::Swap) {
        bgHex = m_swapBg.name(QColor::HexRgb);
        fgHex = "#ffffff";
    } else {
        const StateStyle st = styleForState(m_info.state);
        bgHex = QString::fromLatin1(st.bg);
        fgHex = QString::fromLatin1(st.fg);
    }

    const QString borderCss = m_selected
        ? QStringLiteral("2px solid #ffffff")
        : QStringLiteral("1px solid #303030");

    setText(serverName());
    setStyleSheet(QString(
        "QLabel {"
        "  background-color: %1;"
        "  color: %2;"
        "  border: %3;"
        "  border-radius: 4px;"
        "  font-weight: bold;"
        "}"
    ).arg(bgHex, fgHex, borderCss));
}
