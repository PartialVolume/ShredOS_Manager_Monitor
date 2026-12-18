#include "MonitorWindow.h"
#include "ConfigManager.h"
#include "ManageServersDialog.h"
#include "PreferencesDialog.h"
#include "ServerCell.h"
#include "ServerPollWorker.h"
#include "StatusTooltipPopup.h"
#include "HelpDialog.h"

#include <QAction>
#include <QApplication>
#include <QColor>
#include <QDialog>
#include <QEvent>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeyEvent>
#include <QLabel>
#include <QLayoutItem>
#include <QMenu>
#include <QMenuBar>
#include <QMetaObject>
#include <QMoveEvent>
#include <QResizeEvent>
#include <QSettings>
#include <QThread>
#include <QTimer>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWidget>
#include <algorithm>
#include <cmath>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

MonitorWindow::MonitorWindow(
    const std::vector<ServerInfo>& servers,
    const QString& initialConfigPath,
    int columns,
    QWidget* parent
)
    : QMainWindow(parent),
      m_columns(std::max(1, columns)),
      m_serversConfigPath(initialConfigPath.trimmed().isEmpty() ? defaultServersConfigPath() : initialConfigPath.trimmed()) {
    // Required so queued cross-thread signals from ServerPollWorker can pass these types safely.
    qRegisterMetaType<ServerInfo>("ServerInfo");
    qRegisterMetaType<std::vector<ServerInfo>>("std::vector<ServerInfo>");

    QSettings settings;
    m_flashSwapServers = settings.value("preferences/flash_swap_servers", true).toBool();

    setWindowTitle("Hotplug Nwipe Manager Monitor");
    setWindowIcon(QIcon(":/icons/nwipe-monitor.png"));

    // Menu bar
    QMenu* fileMenu = menuBar()->addMenu("&File");
    QAction* manageServersAction = fileMenu->addAction("&Manage Servers...");
    connect(manageServersAction, &QAction::triggered, this, &MonitorWindow::openManageServersDialog);

    QAction* preferencesAction = fileMenu->addAction("&Preferences...");
    connect(preferencesAction, &QAction::triggered, this, &MonitorWindow::openPreferencesDialog);

    // 1. Add the Help menu to the right of the File menu
    QMenu* helpMenu = menuBar()->addMenu(tr("&Help"));
    QAction* helpAction = helpMenu->addAction(tr("&Nwipe Monitor Help"));
    helpAction->setShortcut(QKeySequence::HelpContents); // F1
    connect(helpAction, &QAction::triggered, this, &MonitorWindow::onShowHelp);

    // Floating callout tooltip; hide it automatically when the app loses focus.
    m_tooltipPopup = new StatusTooltipPopup(this);
    if (qApp) {
        connect(qApp, &QApplication::applicationStateChanged, this, &MonitorWindow::onApplicationStateChanged);
    }

    // Main toolbar controls
    auto* toolbar = addToolBar("Controls");
    toolbar->setMovable(false);

    // Add a Help button/action on the toolbar
    toolbar->addAction(helpAction);
    toolbar->addSeparator();

    m_pinTooltipAction = toolbar->addAction("Pin Tooltip");
    m_pinTooltipAction->setCheckable(true);
    m_pinTooltipAction->setToolTip("Keep the connected tooltip open for inspection (Esc to unpin)");
    m_pinTooltipAction->setEnabled(false);
    connect(m_pinTooltipAction, &QAction::toggled, this, &MonitorWindow::onPinTooltipToggled);

    toolbar->addSeparator();

    const bool savedPollingEnabled = settings.value("polling/enabled", true).toBool();

    m_pollToggleAction = toolbar->addAction(savedPollingEnabled ? "Polling: ON (2s)" : "Polling: OFF");
    m_pollToggleAction->setCheckable(true);
    m_pollToggleAction->setChecked(savedPollingEnabled);
    m_pollToggleAction->setToolTip("Start or stop background polling every 2 seconds");
    connect(m_pollToggleAction, &QAction::toggled, this, &MonitorWindow::onPollToggleChanged);

    auto* pollNowAction = toolbar->addAction("Poll Now");
    pollNowAction->setToolTip("Run an immediate background poll cycle");
    connect(pollNowAction, &QAction::triggered, this, &MonitorWindow::requestImmediatePoll);

    auto* central = new QWidget(this);
    auto* rootLayout = new QVBoxLayout(central);
    rootLayout->setSpacing(10);
    rootLayout->setContentsMargins(10, 10, 10, 10);

    // Top summary status bar
    auto* summaryFrame = new QFrame(central);
    summaryFrame->setFrameShape(QFrame::StyledPanel);
    summaryFrame->setStyleSheet(
        "QFrame {"
        "  background-color: #161b22;"
        "  border: 1px solid #30363d;"
        "  border-radius: 4px;"
        "}"
    );
    auto* summaryLayout = new QHBoxLayout(summaryFrame);
    summaryLayout->setContentsMargins(12, 6, 12, 6);
    summaryLayout->setSpacing(18);

    m_wipingCountLabel = new QLabel("Wiping Drives: 0", summaryFrame);
    m_wipingCountLabel->setStyleSheet("color: #4ade80; font-weight: bold; border: none; background: transparent;");

    m_swapDrivesCountLabel = new QLabel("Swap Ready Drives: 0", summaryFrame);
    m_swapDrivesCountLabel->setStyleSheet("color: #f87171; font-weight: bold; border: none; background: transparent;");

    m_idleCountLabel = new QLabel("Idle Servers: 0", summaryFrame);
    m_idleCountLabel->setStyleSheet("color: #cbd5e1; font-weight: bold; border: none; background: transparent;");

    m_swapCountLabel = new QLabel("Swap Ready Servers: 0", summaryFrame);
    m_swapCountLabel->setStyleSheet("color: #f87171; font-weight: bold; border: none; background: transparent;");

    m_totalCountLabel = new QLabel("Total Servers: 0", summaryFrame);
    m_totalCountLabel->setStyleSheet("color: #94a3b8; border: none; background: transparent;");

    summaryLayout->addWidget(m_wipingCountLabel);
    summaryLayout->addWidget(m_swapDrivesCountLabel);
    summaryLayout->addWidget(m_idleCountLabel);
    summaryLayout->addWidget(m_swapCountLabel);
    summaryLayout->addStretch(1);
    summaryLayout->addWidget(m_totalCountLabel);

    rootLayout->addWidget(summaryFrame);

    // Central server tile grid
    m_gridContainer = new QWidget(central);
    m_gridLayout = new QGridLayout(m_gridContainer);
    m_gridLayout->setSpacing(6);
    m_gridLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->addWidget(m_gridContainer, 1);

    // Bottom detail bar showing metadata for the currently selected server
    auto* detailFrame = new QFrame(central);
    detailFrame->setFrameShape(QFrame::StyledPanel);
    detailFrame->setStyleSheet(
        "QFrame {"
        "  background-color: #1e1e1e;"
        "  border: 1px solid #3c3c3c;"
        "  border-radius: 4px;"
        "}"
    );

    auto* detailLayout = new QHBoxLayout(detailFrame);
    detailLayout->setContentsMargins(12, 8, 12, 8);

    m_detailTitle = new QLabel("Selected: None", detailFrame);
    m_detailTitle->setStyleSheet("color: #ffffff; font-weight: bold; border: none; background: transparent;");

    m_detailBody = new QLabel("No servers configured. Use File -> Manage Servers... to add hosts or scan a subnet.", detailFrame);
    m_detailBody->setStyleSheet("color: #d0d0d0; border: none; background: transparent;");
    m_detailBody->setWordWrap(true);

    detailLayout->addWidget(m_detailTitle);
    detailLayout->addWidget(m_detailBody, 1);

    rootLayout->addWidget(detailFrame);
    setCentralWidget(central);

    // Move network polling onto a dedicated worker thread so HTTP timeouts never stall the UI.
    m_pollThread = new QThread(this);
    m_pollWorker = new ServerPollWorker();
    m_pollWorker->moveToThread(m_pollThread);

    connect(m_pollThread, &QThread::finished, m_pollWorker, &QObject::deleteLater);
    connect(this, &MonitorWindow::startBackgroundPolling, m_pollWorker, &ServerPollWorker::startPolling);
    connect(this, &MonitorWindow::stopBackgroundPolling, m_pollWorker, &ServerPollWorker::stopPolling);
    connect(this, &MonitorWindow::triggerImmediatePoll, m_pollWorker, &ServerPollWorker::pollOnce);
    connect(this, &MonitorWindow::pushServersToWorker, m_pollWorker, &ServerPollWorker::syncServers);
    connect(m_pollWorker, &ServerPollWorker::pollCompleted, this, &MonitorWindow::onPollCompleted);

    m_pollThread->start();

    // 25 FPS timer driving the smooth red pulse animation for servers needing a drive swap.
    m_pulseClock.start();
    m_pulseTimer = new QTimer(this);
    m_pulseTimer->setInterval(40);
    connect(m_pulseTimer, &QTimer::timeout, this, &MonitorWindow::updateSwapPulse);
    m_pulseTimer->start();

    rebuildServerGrid(servers);
    updatePollingStateForHosts();
}

MonitorWindow::~MonitorWindow() {
    // Stop active network replies synchronously on the worker thread before tearing down QThread.
    if (m_pollThread) {
        QMetaObject::invokeMethod(m_pollWorker, "stopPolling", Qt::BlockingQueuedConnection);
        m_pollThread->quit();
        m_pollThread->wait();
    }
}

void MonitorWindow::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape && m_pinTooltipAction->isChecked()) {
        m_pinTooltipAction->setChecked(false);
        return;
    }
    QMainWindow::keyPressEvent(event);
}

void MonitorWindow::changeEvent(QEvent* event) {
    QMainWindow::changeEvent(event);
    if (event && event->type() == QEvent::WindowStateChange) {
        if (isMinimized()) {
            m_tooltipPopup->hide();
        } else if (isActiveWindow()) {
            restorePinnedTooltipIfNeeded();
        }
    }
}

void MonitorWindow::moveEvent(QMoveEvent* event) {
    QMainWindow::moveEvent(event);
    repositionPinnedTooltipIfNeeded();
}

void MonitorWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    repositionPinnedTooltipIfNeeded();
}

void MonitorWindow::onApplicationStateChanged(Qt::ApplicationState state) {
    // Avoid leaving an orphaned floating tooltip visible over other desktop windows.
    if (state != Qt::ApplicationActive) {
        m_tooltipPopup->hide();
    } else if (!isMinimized()) {
        restorePinnedTooltipIfNeeded();
    }
}

void MonitorWindow::openManageServersDialog() {
    std::vector<ServerInfo> currentList;
    currentList.reserve(m_cellOrder.size());
    for (const ServerCell* cell : m_cellOrder) {
        if (cell) {
            currentList.push_back(cell->info());
        }
    }

    ManageServersDialog dlg(currentList, m_serversConfigPath, this);
    if (dlg.exec() == QDialog::Accepted) {
        m_serversConfigPath = dlg.configPath();
        QSettings settings;
        settings.setValue("config/servers_path", m_serversConfigPath);

        rebuildServerGrid(dlg.servers());
        updatePollingStateForHosts();
    }
}

void MonitorWindow::openPreferencesDialog() {
    PreferencesDialog dlg(m_flashSwapServers, this);
    if (dlg.exec() == QDialog::Accepted) {
        m_flashSwapServers = dlg.flashSwapServers();
        QSettings settings;
        settings.setValue("preferences/flash_swap_servers", m_flashSwapServers);
        applySwapColorState();
    }
}

void MonitorWindow::onCellSelected(const QString& name) {
    m_selectedName = name;
    const bool hasSelection = !m_selectedName.isEmpty();
    m_pinTooltipAction->setEnabled(hasSelection || !m_hoveredName.isEmpty());

    for (ServerCell* cell : m_cellOrder) {
        cell->setSelected(cell->serverName() == m_selectedName);
    }
    refreshDetailBar();

    // If pinned mode is active, clicking another server retargets the pinned popup to it.
    if (m_pinTooltipAction->isChecked()) {
        m_pinnedName = m_selectedName;
        showPopupForServer(m_pinnedName);
    }
}

void MonitorWindow::onCellStatusChanged(const QString& name) {
    if (name == m_selectedName) {
        refreshDetailBar();
    }
    // Live-refresh the floating tooltip if it is currently showing this server.
    const QString activePopupTarget = m_pinTooltipAction->isChecked() ? m_pinnedName : m_hoveredName;
    if (!activePopupTarget.isEmpty() && name == activePopupTarget && m_tooltipPopup->isVisible()) {
        showPopupForServer(activePopupTarget);
    }
}

void MonitorWindow::onCellHovered(const QString& name, const QRect& globalRect) {
    Q_UNUSED(globalRect);
    m_hoveredName = name;
    m_pinTooltipAction->setEnabled(!m_selectedName.isEmpty() || !m_hoveredName.isEmpty());

    if (!m_pinTooltipAction->isChecked() && isActiveWindow() && !isMinimized()) {
        showPopupForServer(name);
    }
}

void MonitorWindow::onCellHoverLeft(const QString& name) {
    if (m_hoveredName == name) {
        m_hoveredName.clear();
    }
    if (!m_pinTooltipAction->isChecked() && m_hoveredName.isEmpty()) {
        m_tooltipPopup->hide();
    }
}

void MonitorWindow::onPinTooltipToggled(bool checked) {
    if (checked) {
        // Prefer the currently hovered server, falling back to the selected server.
        const QString target = !m_hoveredName.isEmpty() ? m_hoveredName : m_selectedName;
        if (target.isEmpty()) {
            m_pinTooltipAction->setChecked(false);
            return;
        }
        m_pinnedName = target;
        if (isActiveWindow() && !isMinimized()) {
            showPopupForServer(m_pinnedName);
        }
    } else {
        m_pinnedName.clear();
        m_tooltipPopup->setPinnedStyle(false);
        if (!m_hoveredName.isEmpty() && isActiveWindow() && !isMinimized()) {
            showPopupForServer(m_hoveredName);
        } else {
            m_tooltipPopup->hide();
        }
    }
}

void MonitorWindow::onPollToggleChanged(bool checked) {
    QSettings settings;
    settings.setValue("polling/enabled", checked);

    if (checked) {
        m_pollToggleAction->setText("Polling: ON (2s)");
        if (!m_cellOrder.empty()) {
            emit startBackgroundPolling(kDefaultPollIntervalMs);
        }
    } else {
        m_pollToggleAction->setText("Polling: OFF");
        emit stopBackgroundPolling();
    }
}

void MonitorWindow::requestImmediatePoll() {
    if (!m_cellOrder.empty()) {
        emit triggerImmediatePoll();
    }
}

void MonitorWindow::onPollCompleted(const std::vector<ServerInfo>& updatedServers) {
    for (const ServerInfo& srv : updatedServers) {
        const QString qName = QString::fromStdString(srv.name);
        auto it = m_cells.find(qName);
        if (it != m_cells.end() && it->second != nullptr) {
            it->second->updateInfo(srv);
        }
    }
    refreshSummaryCounts();
    applySwapColorState();
}

void MonitorWindow::updateSwapPulse() {
    if (!m_flashSwapServers) {
        return;
    }

    // Smooth sinusoidal 2-second pulse between dark crimson and bright red.
    constexpr qint64 kPeriodMs = 2000;
    const qint64 elapsedMs = m_pulseClock.elapsed() % kPeriodMs;
    const double phase = static_cast<double>(elapsedMs) / static_cast<double>(kPeriodMs);
    const double blend = 0.5 - 0.5 * std::cos(2.0 * M_PI * phase);

    const QColor darkRed("#5c0000");
    const QColor brightRed("#ff2a2a");
    const QColor currentRed = interpolateColor(darkRed, brightRed, blend);

    for (ServerCell* cell : m_cellOrder) {
        if (cell->state() == ServerState::Swap) {
            cell->setSwapBgColor(currentRed);
        }
    }
}

void MonitorWindow::updatePollingStateForHosts() {
    if (m_cellOrder.empty()) {
        emit stopBackgroundPolling();
        return;
    }
    if (m_pollToggleAction && m_pollToggleAction->isChecked()) {
        m_pollToggleAction->setText("Polling: ON (2s)");
        emit startBackgroundPolling(kDefaultPollIntervalMs);
    }
}

void MonitorWindow::rebuildServerGrid(const std::vector<ServerInfo>& servers) {
    m_tooltipPopup->hide();
    m_hoveredName.clear();
    m_pinnedName.clear();
    m_pinTooltipAction->setChecked(false);

    // Tear down any existing grid cells before repopulating.
    while (QLayoutItem* item = m_gridLayout->takeAt(0)) {
        if (QWidget* w = item->widget()) {
            w->deleteLater();
        }
        delete item;
    }

    m_cells.clear();
    m_serverIndexMap.clear();
    m_cellOrder.clear();

    for (size_t i = 0; i < servers.size(); ++i) {
        const int row = static_cast<int>(i) / m_columns;
        const int col = static_cast<int>(i) % m_columns;
        auto* cell = new ServerCell(servers[i], m_gridContainer);
        m_gridLayout->addWidget(cell, row, col);

        const QString qName = cell->serverName();
        m_serverIndexMap[qName] = static_cast<int>(i) + 1;
        m_cells[qName] = cell;
        m_cellOrder.push_back(cell);

        connect(cell, &ServerCell::selected, this, &MonitorWindow::onCellSelected);
        connect(cell, &ServerCell::statusChanged, this, &MonitorWindow::onCellStatusChanged);
        connect(cell, &ServerCell::hovered, this, &MonitorWindow::onCellHovered);
        connect(cell, &ServerCell::hoverLeft, this, &MonitorWindow::onCellHoverLeft);
    }

    // Preserve the active selection across grid rebuilds if that server still exists.
    if (!m_selectedName.isEmpty() && m_cells.find(m_selectedName) != m_cells.end()) {
        for (ServerCell* cell : m_cellOrder) {
            cell->setSelected(cell->serverName() == m_selectedName);
        }
    } else {
        m_selectedName.clear();
    }

    const bool hasSelection = !m_selectedName.isEmpty();
    m_pinTooltipAction->setEnabled(hasSelection);
    m_totalCountLabel->setText(QString("Total Servers: %1").arg(m_cellOrder.size()));

    refreshSummaryCounts();
    refreshDetailBar();
    applySwapColorState();
    syncWorkerSnapshot();
}

void MonitorWindow::applySwapColorState() {
    if (m_flashSwapServers) {
        updateSwapPulse();
        return;
    }
    const QColor staticRed(styleForState(ServerState::Swap).bg);
    for (ServerCell* cell : m_cellOrder) {
        if (cell && cell->state() == ServerState::Swap) {
            cell->setSwapBgColor(staticRed);
        }
    }
}

void MonitorWindow::showPopupForServer(const QString& name) {
    if (isMinimized() || !isActiveWindow()) {
        return;
    }
    auto it = m_cells.find(name);
    if (it == m_cells.end() || it->second == nullptr) {
        return;
    }
    const ServerCell* cell = it->second;
    m_tooltipPopup->showConnectedToRect(cell->info(), cell->globalCellRect(), m_pinTooltipAction->isChecked());
}

void MonitorWindow::restorePinnedTooltipIfNeeded() {
    if (m_pinTooltipAction && m_pinTooltipAction->isChecked() && !m_pinnedName.isEmpty() && !isMinimized() && isActiveWindow()) {
        showPopupForServer(m_pinnedName);
    }
}

void MonitorWindow::repositionPinnedTooltipIfNeeded() {
    // Keep the pinned callout pointer anchored to its cell when the main window moves or resizes.
    if (m_pinTooltipAction && m_pinTooltipAction->isChecked() && !m_pinnedName.isEmpty() && m_tooltipPopup->isVisible()) {
        showPopupForServer(m_pinnedName);
    }
}

void MonitorWindow::refreshSummaryCounts() {
    int wipingDrives = 0;
    int swapReadyDrives = 0;
    int idleServers = 0;
    int swapServers = 0;

    for (const ServerCell* cell : m_cellOrder) {
        if (!cell) {
            continue;
        }
        const ServerInfo& info = cell->info();
        wipingDrives += info.drivesWiping;
        swapReadyDrives += info.drivesReadySucceeded + info.drivesReadyFailed;

        switch (cell->state()) {
            case ServerState::Wiping:
                break;
            case ServerState::Idle:
                ++idleServers;
                break;
            case ServerState::Swap:
                ++swapServers;
                break;
        }
    }

    m_wipingCountLabel->setText(QString("Wiping Drives: %1").arg(wipingDrives));
    m_swapDrivesCountLabel->setText(QString("Swap Ready Drives: %1").arg(swapReadyDrives));
    m_idleCountLabel->setText(QString("Idle Servers: %1").arg(idleServers));
    m_swapCountLabel->setText(QString("Swap Ready Servers: %1").arg(swapServers));
}

void MonitorWindow::syncWorkerSnapshot() {
    std::vector<ServerInfo> snapshot;
    snapshot.reserve(m_cellOrder.size());
    for (const ServerCell* cell : m_cellOrder) {
        if (cell) {
            snapshot.push_back(cell->info());
        }
    }
    emit pushServersToWorker(snapshot);
}

void MonitorWindow::refreshDetailBar() {
    if (m_selectedName.isEmpty()) {
        m_detailTitle->setText("Selected: None");
        if (m_cellOrder.empty()) {
            m_detailBody->setText("No servers configured. Use File -> Manage Servers... to add hosts or scan a subnet.");
        } else {
            m_detailBody->setText("Click any server cell to inspect its Nwipe Manager status.");
        }
        return;
    }

    auto it = m_cells.find(m_selectedName);
    if (it == m_cells.end() || it->second == nullptr) {
        m_detailTitle->setText("Selected: None");
        m_detailBody->setText("Server no longer in grid.");
        return;
    }

    const ServerInfo& info = it->second->info();
    QString stateLabel = "Idle";
    if (info.state == ServerState::Wiping) {
        stateLabel = "Wiping (No drives to swap)";
    } else if (info.state == ServerState::Swap) {
        stateLabel = "Swap Ready (Drives available to swap)";
    }

    m_detailTitle->setText(QString("Selected: %1  [%2]").arg(QString::fromStdString(info.name), stateLabel));
    m_detailBody->setText(QString::fromStdString(info.detail));
}

void MonitorWindow::onShowHelp() {
    HelpDialog dialog(this);
    dialog.exec();
}
