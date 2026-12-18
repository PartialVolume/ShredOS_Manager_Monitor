#pragma once

#include "ServerModel.h"
#include <QElapsedTimer>
#include <QHash>
#include <QMainWindow>
#include <QRect>
#include <QString>
#include <Qt>
#include <unordered_map>
#include <vector>

class QAction;
class QEvent;
class QGridLayout;
class QKeyEvent;
class QLabel;
class QMoveEvent;
class QResizeEvent;
class QThread;
class QTimer;
class QWidget;
class ServerCell;
class ServerPollWorker;
class StatusTooltipPopup;

class MonitorWindow : public QMainWindow {
    Q_OBJECT

public:
    MonitorWindow(
        const std::vector<ServerInfo>& servers,
        const QString& initialConfigPath,
        int columns = 10,
        QWidget* parent = nullptr
    );
    ~MonitorWindow() override;

signals:
    void startBackgroundPolling(int intervalMs);
    void stopBackgroundPolling();
    void triggerImmediatePoll();
    void pushServersToWorker(const std::vector<ServerInfo>& servers);

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void changeEvent(QEvent* event) override;
    void moveEvent(QMoveEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private slots:
    void onApplicationStateChanged(Qt::ApplicationState state);
    void openManageServersDialog();
    void openPreferencesDialog();
    void onCellSelected(const QString& name);
    void onCellStatusChanged(const QString& name);
    void onCellHovered(const QString& name, const QRect& globalRect);
    void onCellHoverLeft(const QString& name);
    void onPinTooltipToggled(bool checked);
    void onPollToggleChanged(bool checked);
    void requestImmediatePoll();
    void onPollCompleted(const std::vector<ServerInfo>& updatedServers);
    void updateSwapPulse();
    void onShowHelp();

private:
    void updatePollingStateForHosts();
    void rebuildServerGrid(const std::vector<ServerInfo>& servers);
    void applySwapColorState();
    void showPopupForServer(const QString& name);
    void restorePinnedTooltipIfNeeded();
    void repositionPinnedTooltipIfNeeded();
    void refreshSummaryCounts();
    void syncWorkerSnapshot();
    void refreshDetailBar();

    int m_columns = 10;
    QString m_serversConfigPath;

    std::unordered_map<QString, ServerCell*> m_cells;
    QHash<QString, int> m_serverIndexMap;
    std::vector<ServerCell*> m_cellOrder;
    QString m_selectedName;
    QString m_hoveredName;
    QString m_pinnedName;

    bool m_flashSwapServers = true;

    QWidget* m_gridContainer = nullptr;
    QGridLayout* m_gridLayout = nullptr;
    StatusTooltipPopup* m_tooltipPopup = nullptr;
    QAction* m_pinTooltipAction = nullptr;
    QAction* m_pollToggleAction = nullptr;

    QLabel* m_wipingCountLabel = nullptr;
    QLabel* m_swapDrivesCountLabel = nullptr;
    QLabel* m_idleCountLabel = nullptr;
    QLabel* m_swapCountLabel = nullptr;
    QLabel* m_totalCountLabel = nullptr;

    QLabel* m_detailTitle = nullptr;
    QLabel* m_detailBody = nullptr;

    QThread* m_pollThread = nullptr;
    ServerPollWorker* m_pollWorker = nullptr;

    QElapsedTimer m_pulseClock;
    QTimer* m_pulseTimer = nullptr;
};
