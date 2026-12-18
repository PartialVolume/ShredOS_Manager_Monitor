#include "ManageServersDialog.h"
#include "ConfigManager.h"

#include <QAbstractSocket>
#include <QByteArray>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHostAddress>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QTcpSocket>
#include <QTimer>
#include <QVBoxLayout>
#include <QVariant>
#include <Qt>
#include <algorithm>
#include <cstdio>
#include <utility>

ManageServersDialog::ManageServersDialog(
    const std::vector<ServerInfo>& currentServers,
    const QString& configPath,
    QWidget* parent
)
    : QDialog(parent),
      m_configPath(configPath),
      m_draftServers(currentServers) {
    setWindowTitle("Manage Nwipe Servers");
    resize(720, 490);

    auto* mainLayout = new QVBoxLayout(this);

    auto* fileRow = new QHBoxLayout();
    fileRow->addWidget(new QLabel("Config File:", this));
    m_configPathEdit = new QLineEdit(m_configPath, this);
    auto* browseBtn = new QPushButton("Browse...", this);
    auto* reloadBtn = new QPushButton("Load File", this);
    auto* saveBtn = new QPushButton("Save File", this);
    fileRow->addWidget(m_configPathEdit, 1);
    fileRow->addWidget(browseBtn);
    fileRow->addWidget(reloadBtn);
    fileRow->addWidget(saveBtn);
    mainLayout->addLayout(fileRow);

    auto* listGroup = new QGroupBox("Configured Servers", this);
    auto* listLayout = new QVBoxLayout(listGroup);

    m_listWidget = new QListWidget(listGroup);
    listLayout->addWidget(m_listWidget);

    auto* addRow = new QHBoxLayout();
    m_nameEdit = new QLineEdit(listGroup);
    m_nameEdit->setPlaceholderText("Label (e.g. srv-01)");
    m_nameEdit->setMaximumWidth(140);

    m_hostEdit = new QLineEdit(listGroup);
    m_hostEdit->setPlaceholderText("IP or hostname (e.g. 192.168.1.51)");

    m_portSpin = new QSpinBox(listGroup);
    m_portSpin->setRange(1, 65535);
    m_portSpin->setValue(8080);

    auto* addBtn = new QPushButton("Add Server", listGroup);
    auto* removeBtn = new QPushButton("Remove Selected", listGroup);

    addRow->addWidget(m_nameEdit);
    addRow->addWidget(m_hostEdit, 1);
    addRow->addWidget(m_portSpin);
    addRow->addWidget(addBtn);
    addRow->addWidget(removeBtn);
    listLayout->addLayout(addRow);

    mainLayout->addWidget(listGroup, 1);

    auto* scanGroup = new QGroupBox("Subnet Scanner (Hotplug Nwipe Manager)", this);
    auto* scanLayout = new QHBoxLayout(scanGroup);

    m_subnetEdit = new QLineEdit("192.168.1.1-192.168.1.254", scanGroup);
    m_subnetEdit->setPlaceholderText("StartIP-EndIP (e.g. 192.168.1.1-192.168.1.254)");

    m_scanPortSpin = new QSpinBox(scanGroup);
    m_scanPortSpin->setRange(1, 65535);
    m_scanPortSpin->setValue(8080);

    m_scanBtn = new QPushButton("Scan Subnet", scanGroup);
    m_scanProgress = new QProgressBar(scanGroup);
    m_scanProgress->setRange(0, 100);
    m_scanProgress->setValue(0);
    m_scanProgress->setMaximumWidth(140);

    scanLayout->addWidget(new QLabel("Range:", scanGroup));
    scanLayout->addWidget(m_subnetEdit, 1);
    scanLayout->addWidget(new QLabel("Port:", scanGroup));
    scanLayout->addWidget(m_scanPortSpin);
    scanLayout->addWidget(m_scanBtn);
    scanLayout->addWidget(m_scanProgress);

    mainLayout->addWidget(scanGroup);

    m_scanStatusLabel = new QLabel("Ready.", this);
    mainLayout->addWidget(m_scanStatusLabel);

    auto* dialogButtons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
        Qt::Horizontal,
        this
    );
    mainLayout->addWidget(dialogButtons);

    connect(browseBtn, &QPushButton::clicked, this, &ManageServersDialog::onBrowseConfig);
    connect(reloadBtn, &QPushButton::clicked, this, &ManageServersDialog::onLoadConfig);
    connect(saveBtn, &QPushButton::clicked, this, &ManageServersDialog::onSaveConfig);
    connect(addBtn, &QPushButton::clicked, this, &ManageServersDialog::onAddServer);
    connect(removeBtn, &QPushButton::clicked, this, &ManageServersDialog::onRemoveSelected);
    connect(m_scanBtn, &QPushButton::clicked, this, &ManageServersDialog::onStartSubnetScan);
    connect(dialogButtons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(dialogButtons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    refreshListWidget();
}

ManageServersDialog::~ManageServersDialog() {
    clearScanQueue();
}

std::vector<ServerInfo> ManageServersDialog::servers() const {
    std::vector<ServerInfo> indexed;
    indexed.reserve(m_draftServers.size());
    for (size_t i = 0; i < m_draftServers.size(); ++i) {
        const int idx = static_cast<int>(i) + 1;
        const std::string label = m_draftServers[i].name.empty()
            ? (QString("srv-%1").arg(idx, 2, 10, QChar('0'))).toStdString()
            : m_draftServers[i].name;
        indexed.push_back(makeHostEntry(idx, label, m_draftServers[i].hostname, m_draftServers[i].port));
    }
    return indexed;
}

QString ManageServersDialog::configPath() const {
    return m_configPathEdit->text().trimmed();
}

void ManageServersDialog::onBrowseConfig() {
    const QString chosen = QFileDialog::getOpenFileName(
        this,
        "Select Servers Config File",
        m_configPathEdit->text(),
        "JSON Files (*.json);;All Files (*)"
    );
    if (!chosen.isEmpty()) {
        m_configPathEdit->setText(chosen);
        onLoadConfig();
    }
}

void ManageServersDialog::onLoadConfig() {
    bool ok = false;
    std::vector<ServerInfo> loaded = loadServersConfigFile(configPath(), &ok);
    if (!ok) {
        QMessageBox::warning(this, "Load Failed", "Could not read or parse the server config file.");
        return;
    }
    m_draftServers = std::move(loaded);
    refreshListWidget();
    m_scanStatusLabel->setText(QString("Loaded %1 server(s) from config.").arg(m_draftServers.size()));
}

void ManageServersDialog::onSaveConfig() {
    if (!saveServersConfigFile(configPath(), servers())) {
        QMessageBox::warning(this, "Save Failed", "Could not write the server config file.");
        return;
    }
    m_scanStatusLabel->setText(QString("Saved %1 server(s) to %2").arg(m_draftServers.size()).arg(configPath()));
}

void ManageServersDialog::onAddServer() {
    const QString host = m_hostEdit->text().trimmed();
    if (host.isEmpty()) {
        return;
    }
    const int nextIdx = static_cast<int>(m_draftServers.size()) + 1;
    QString label = m_nameEdit->text().trimmed();
    if (label.isEmpty()) {
        label = QString("srv-%1").arg(nextIdx, 2, 10, QChar('0'));
    }

    m_draftServers.push_back(
        makeHostEntry(nextIdx, label.toStdString(), host.toStdString(), m_portSpin->value())
    );

    m_nameEdit->clear();
    m_hostEdit->clear();
    refreshListWidget();
}

void ManageServersDialog::onRemoveSelected() {
    const int row = m_listWidget->currentRow();
    if (row >= 0 && row < static_cast<int>(m_draftServers.size())) {
        m_draftServers.erase(m_draftServers.begin() + row);
        refreshListWidget();
    }
}

void ManageServersDialog::onStartSubnetScan() {
    const QStringList parts = m_subnetEdit->text().trimmed().split('-');
    if (parts.size() != 2) {
        QMessageBox::warning(this, "Invalid Range", "Enter IP range as StartIP-EndIP (e.g. 192.168.1.1-192.168.1.254).");
        return;
    }

    QHostAddress startAddr(parts[0].trimmed());
    QHostAddress endAddr(parts[1].trimmed());
    if (startAddr.protocol() != QAbstractSocket::IPv4Protocol ||
        endAddr.protocol() != QAbstractSocket::IPv4Protocol) {
        QMessageBox::warning(this, "Invalid IPv4", "Please provide valid IPv4 addresses.");
        return;
    }

    const quint32 startVal = startAddr.toIPv4Address();
    const quint32 endVal = endAddr.toIPv4Address();
    if (endVal < startVal || (endVal - startVal) > 1024) {
        QMessageBox::warning(this, "Range Too Large", "Select an IPv4 range of up to 1024 addresses.");
        return;
    }

    clearScanQueue();
    for (quint32 v = startVal; v <= endVal; ++v) {
        m_scanQueue.enqueue(QHostAddress(v).toString());
    }

    m_scanTotal = m_scanQueue.size();
    m_scanCompleted = 0;
    m_scanFoundCount = 0;
    m_scanProgress->setRange(0, std::max(1, m_scanTotal));
    m_scanProgress->setValue(0);
    m_scanBtn->setEnabled(false);
    m_scanStatusLabel->setText(
        QString("Scanning %1 hosts on port %2...").arg(m_scanTotal).arg(m_scanPortSpin->value())
    );

    launchNextScanProbes();
}

bool ManageServersDialog::responseMatchesNwipeManager(const QString& text) {
    return text.contains("hotplug_nwipe_manager", Qt::CaseInsensitive) ||
           text.contains("Hotplug Nwipe Manager", Qt::CaseInsensitive) ||
           text.contains("ShredOS Parallel Nwipe Manager", Qt::CaseInsensitive);
}

void ManageServersDialog::clearScanQueue() {
    m_scanQueue.clear();
    for (QTcpSocket* sock : std::as_const(m_activeProbes)) {
        if (sock) {
            sock->disconnect(this);
            sock->abort();
            sock->deleteLater();
        }
    }
    m_activeProbes.clear();
}

void ManageServersDialog::launchNextScanProbes() {
    constexpr int kMaxConcurrentProbes = 32;
    const quint16 port = static_cast<quint16>(m_scanPortSpin->value());

    while (m_activeProbes.size() < kMaxConcurrentProbes && !m_scanQueue.isEmpty()) {
        const QString ip = m_scanQueue.dequeue();
        auto* sock = new QTcpSocket(this);
        m_activeProbes.insert(sock);

        auto* timeoutTimer = new QTimer(sock);
        timeoutTimer->setSingleShot(true);
        timeoutTimer->setInterval(1500);

        connect(timeoutTimer, &QTimer::timeout, this, [this, sock, ip]() {
            finishSingleProbe(sock, ip, false);
        });

        connect(sock, &QTcpSocket::connected, this, [sock, timeoutTimer, ip]() {
            timeoutTimer->start();
            const QByteArray req =
                "GET /api/status HTTP/1.1\r\n"
                "Host: " + ip.toLatin1() + "\r\n"
                "Connection: close\r\n\r\n";
            sock->write(req);
        });

        connect(sock, &QTcpSocket::readyRead, this, [this, sock, timeoutTimer, ip]() {
            const QByteArray combined = sock->property("rx_buf").toByteArray() + sock->readAll();
            sock->setProperty("rx_buf", combined);
            if (responseMatchesNwipeManager(QString::fromUtf8(combined))) {
                timeoutTimer->stop();
                finishSingleProbe(sock, ip, true);
            }
        });

        connect(sock, &QTcpSocket::disconnected, this, [this, sock, timeoutTimer, ip]() {
            timeoutTimer->stop();
            const QString text = QString::fromUtf8(sock->property("rx_buf").toByteArray());
            finishSingleProbe(sock, ip, responseMatchesNwipeManager(text));
        });

        connect(sock, &QTcpSocket::errorOccurred, this, [this, sock, timeoutTimer, ip](QAbstractSocket::SocketError) {
            timeoutTimer->stop();
            finishSingleProbe(sock, ip, false);
        });

        sock->connectToHost(ip, port);
    }

    if (m_activeProbes.isEmpty() && m_scanQueue.isEmpty()) {
        m_scanBtn->setEnabled(true);
        m_scanStatusLabel->setText(
            QString("Scan complete: found %1 hotplug Nwipe Manager host(s) across %2 address(es).")
                .arg(m_scanFoundCount)
                .arg(m_scanTotal)
        );
    }
}

void ManageServersDialog::finishSingleProbe(QTcpSocket* sock, const QString& ip, bool isNwipeManager) {
    if (!m_activeProbes.contains(sock)) {
        return;
    }
    m_activeProbes.remove(sock);
    sock->disconnect(this);
    sock->abort();
    sock->deleteLater();

    ++m_scanCompleted;
    m_scanProgress->setValue(m_scanCompleted);

    if (isNwipeManager) {
        const int portVal = m_scanPortSpin->value();
        const std::string hostStd = ip.toStdString();
        const bool alreadyListed = std::any_of(
            m_draftServers.begin(),
            m_draftServers.end(),
            [&](const ServerInfo& s) { return s.hostname == hostStd && s.port == portVal; }
        );
        if (!alreadyListed) {
            const int nextIdx = static_cast<int>(m_draftServers.size()) + 1;
            char labelBuf[32];
            std::snprintf(labelBuf, sizeof(labelBuf), "srv-%02d", nextIdx);
            m_draftServers.push_back(makeHostEntry(nextIdx, labelBuf, hostStd, portVal));
            ++m_scanFoundCount;
            refreshListWidget();
        }
    }

    launchNextScanProbes();
}

void ManageServersDialog::refreshListWidget() {
    m_listWidget->clear();
    for (size_t i = 0; i < m_draftServers.size(); ++i) {
        const ServerInfo& s = m_draftServers[i];
        const QString label = s.name.empty()
            ? QString("srv-%1").arg(static_cast<int>(i) + 1, 2, 10, QChar('0'))
            : QString::fromStdString(s.name);
        m_listWidget->addItem(
            QString("%1  ->  %2:%3")
                .arg(label)
                .arg(QString::fromStdString(s.hostname))
                .arg(s.port)
        );
    }
}
