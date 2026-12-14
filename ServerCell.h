#pragma once

#include "ServerModel.h"
#include <QColor>
#include <QLabel>
#include <QRect>
#include <QString>
#include <QtGlobal>

class QEnterEvent;
class QEvent;
class QMouseEvent;

class ServerCell : public QLabel {
    Q_OBJECT

public:
    explicit ServerCell(const ServerInfo& server, QWidget* parent = nullptr);

    const ServerInfo& info() const { return m_info; }
    QString serverName() const { return QString::fromStdString(m_info.name); }
    ServerState state() const { return m_info.state; }

    void setSelected(bool selected);
    void setSwapBgColor(const QColor& color);
    void updateInfo(const ServerInfo& newInfo);
    QRect globalCellRect() const;

signals:
    void selected(const QString& name);
    void statusChanged(const QString& name);
    void hovered(const QString& name, const QRect& globalRect);
    void hoverLeft(const QString& name);

protected:
    void mousePressEvent(QMouseEvent* event) override;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    void enterEvent(QEnterEvent* event) override;
#else
    void enterEvent(QEvent* event) override;
#endif
    void leaveEvent(QEvent* event) override;

private:
    void applyStyle();

    ServerInfo m_info;
    QColor m_swapBg;
    bool m_selected = false;
};
