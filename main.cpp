#include <QAbstractSocket>
#include <QAction>
#include <QApplication>
#include <QByteArray>
#include <QColor>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QEnterEvent>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHash>
#include <QHBoxLayout>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMetaType>
#include <QMouseEvent>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPainterPath>
#include <QPoint>
#include <QProgressBar>
#include <QPushButton>
#include <QQueue>
#include <QRadioButton>
#include <QRect>
#include <QScreen>
#include <QSet>
#include <QSettings>
#include <QSpinBox>
#include <QStandardPaths>
#include <QString>
#include <QTcpSocket>
#include <QThread>
#include <QTimer>
#include <QToolBar>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>
#include <Qt>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

constexpr int kDefaultPollIntervalMs = 2000;

enum class ServerState {
    Wiping,
    Idle,
    Swap
};

struct DriveEntry {
    std::string bay;
    std::string size;
    std::string model;
    std::string serial;
    std::string status;
};

struct ServerInfo {
    int index = 0;
    std::string name;
    std::string hostname;
    int port = 8080;
    std::string uuid;
    std::string serial;
    int drivesWiping = 0;
    int drivesReadySucceeded = 0;
    int drivesReadyFailed = 0;
    int wipeProgressPct = 0;
    std::vector<DriveEntry> drives;
    ServerState state = ServerState::Idle;
    std::string detail;
};

Q_DECLARE_METATYPE(ServerInfo)
Q_DECLARE_METATYPE(std::vector<ServerInfo>)

struct StateStyle {
    const char* bg;
    const char* fg;
    const char* summary;
};

static StateStyle styleForState(ServerState state) {
    switch (state) {
        case ServerState::Wiping:
            return {"#2e7d32", "#ffffff", "Wiping in progress, no drives to swap"};
        case ServerState::Idle:
            return {"#757575", "#ffffff", "Idle, waiting for drives"};
        case ServerState::Swap:
            return {"#8e0000", "#ffffff", "Drives available to swap"};
    }
    return {"#757575", "#ffffff", "Idle, waiting for drives"};
}

static std::string formatServerDetail(const ServerInfo& info) {
    char headerBuf[320];
    std::snprintf(
        headerBuf,
        sizeof(headerBuf),
        "Host: %s:%d | UUID: %s | Serial: %s | Wiping: %d | Ready OK: %d | Ready Fail: %d",
        info.hostname.c_str(),
        info.port,
        info.uuid.empty() ? "N/A" : info.uuid.c_str(),
        info.serial.empty() ? "N/A" : info.serial.c_str(),
        info.drivesWiping,
        info.drivesReadySucceeded,
        info.drivesReadyFailed
    );
    return std::string(headerBuf);
}

static ServerInfo makeHostEntry(int index, const std::string& name, const std::string& hostname, int port) {
    ServerInfo info;
    info.index = index;
    info.name = name;
    info.hostname = hostname;
    info.port = port;
    info.state = ServerState::Idle;
    info.detail = formatServerDetail(info);
    return info;
}

static QColor interpolateColor(const QColor& a, const QColor& b, double t) {
    const double clamped = std::clamp(t, 0.0, 1.0);
    const int r = static_cast<int>(std::lround(a.red() + (b.red() - a.red()) * clamped));
    const int g = static_cast<int>(std::lround(a.green() + (b.green() - a.green()) * clamped));
    const int bl = static_cast<int>(std::lround(a.blue() + (b.blue() - a.blue()) * clamped));
    return QColor(r, g, bl);
}

static QString defaultServersConfigPath() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir().mkpath(dir);
    return dir + "/servers.json";
}

static QString resolveInitialServersConfigPath() {
    QSettings settings;
    const QString savedPath = settings.value("config/servers_path").toString().trimmed();
    if (!savedPath.isEmpty()) {
        return savedPath;
    }
    return defaultServersConfigPath();
}

static bool saveServersConfigFile(const QString& filePath, const std::vector<ServerInfo>& servers) {
    QJsonArray arr;
    for (const ServerInfo& srv : servers) {
        QJsonObject obj;
        obj["name"] = QString::fromStdString(srv.name);
        obj["hostname"] = QString::fromStdString(srv.hostname);
        obj["port"] = srv.port;
        arr.append(obj);
    }

    QJsonObject root;
    root["servers"] = arr;

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return true;
}

static std::vector<ServerInfo> loadServersConfigFile(const QString& filePath, bool* okOut = nullptr) {
    if (okOut) *okOut = false;
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }

    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        return {};
    }

    const QJsonArray arr = doc.object().value("servers").toArray();
    std::vector<ServerInfo> out;
    out.reserve(static_cast<size_t>(arr.size()));

    int idx = 1;
    for (const QJsonValue& val : arr) {
        if (!val.isObject()) continue;
        const QJsonObject obj = val.toObject();
        const QString host = obj.value("hostname").toString().trimmed();
        if (host.isEmpty()) continue;

        const QString name = obj.value("name").toString().trimmed().isEmpty()
            ? QString("srv-%1").arg(idx, 2, 10, QChar('0'))
            : obj.value("name").toString().trimmed();
        const int port = std::clamp(obj.value("port").toInt(8080), 1, 65535);

        out.push_back(makeHostEntry(idx, name.toStdString(), host.toStdString(), port));
        ++idx;
    }

    if (okOut) *okOut = true;
    return out;
}

class PreferencesDialog : public QDialog {
    Q_OBJECT

public:
    explicit PreferencesDialog(bool flashSwapServers, QWidget* parent = nullptr)
        : QDialog(parent) {
        setWindowTitle("Preferences");
        setModal(true);

        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(16, 14, 16, 14);
        layout->setSpacing(12);

        m_flashRadio = new QRadioButton("Flash 'red' servers that need drives swapped", this);
        m_flashRadio->setChecked(flashSwapServers);
        layout->addWidget(m_flashRadio);

        auto* buttons = new QDialogButtonBox(
            QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
            Qt::Horizontal,
            this
        );
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(buttons);
    }

    bool flashSwapServers() const {
        return m_flashRadio && m_flashRadio->isChecked();
    }

private:
    QRadioButton* m_flashRadio = nullptr;
};

class ManageServersDialog : public QDialog {
    Q_OBJECT

public:
    explicit ManageServersDialog(
        const std::vector<ServerInfo>& currentServers,
        const QString& configPath,
        QWidget* parent = nullptr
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

    ~ManageServersDialog() override {
        clearScanQueue();
    }

    std::vector<ServerInfo> servers() const {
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

    QString configPath() const {
        return m_configPathEdit->text().trimmed();
    }

private slots:
    void onBrowseConfig() {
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

    void onLoadConfig() {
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

    void onSaveConfig() {
        if (!saveServersConfigFile(configPath(), servers())) {
            QMessageBox::warning(this, "Save Failed", "Could not write the server config file.");
            return;
        }
        m_scanStatusLabel->setText(QString("Saved %1 server(s) to %2").arg(m_draftServers.size()).arg(configPath()));
    }

    void onAddServer() {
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

    void onRemoveSelected() {
        const int row = m_listWidget->currentRow();
        if (row >= 0 && row < static_cast<int>(m_draftServers.size())) {
            m_draftServers.erase(m_draftServers.begin() + row);
            refreshListWidget();
        }
    }

    void onStartSubnetScan() {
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

private:
    static bool responseMatchesNwipeManager(const QString& text) {
        return text.contains("hotplug_nwipe_manager", Qt::CaseInsensitive) ||
               text.contains("Hotplug Nwipe Manager", Qt::CaseInsensitive) ||
               text.contains("ShredOS Parallel Nwipe Manager", Qt::CaseInsensitive);
    }

    void clearScanQueue() {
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

    void launchNextScanProbes() {
        constexpr int kMaxConcurrentProbes = 32;
        const quint16 port = static_cast<quint16>(m_scanPortSpin->value());

        while (m_activeProbes.size() < kMaxConcurrentProbes && !m_scanQueue.isEmpty()) {
            const QString ip = m_scanQueue.dequeue();
            auto* sock = new QTcpSocket(this);
            m_activeProbes.insert(sock);

            auto* timeoutTimer = new QTimer(sock);
            timeoutTimer->setSingleShot(true);
            timeoutTimer->setInterval(350);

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

    void finishSingleProbe(QTcpSocket* sock, const QString& ip, bool isNwipeManager) {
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

    void refreshListWidget() {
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

    QString m_configPath;
    std::vector<ServerInfo> m_draftServers;

    QLineEdit* m_configPathEdit = nullptr;
    QListWidget* m_listWidget = nullptr;
    QLineEdit* m_nameEdit = nullptr;
    QLineEdit* m_hostEdit = nullptr;
    QSpinBox* m_portSpin = nullptr;

    QLineEdit* m_subnetEdit = nullptr;
    QSpinBox* m_scanPortSpin = nullptr;
    QPushButton* m_scanBtn = nullptr;
    QProgressBar* m_scanProgress = nullptr;
    QLabel* m_scanStatusLabel = nullptr;

    QQueue<QString> m_scanQueue;
    QSet<QTcpSocket*> m_activeProbes;
    int m_scanTotal = 0;
    int m_scanCompleted = 0;
    int m_scanFoundCount = 0;
};

class ServerPollWorker : public QObject {
    Q_OBJECT

public:
    explicit ServerPollWorker(QObject* parent = nullptr)
        : QObject(parent) {}

public slots:
    void startPolling(int intervalMs) {
        ensureInitialized();
        m_timer->setInterval(std::max(250, intervalMs));
        if (!m_timer->isActive()) {
            m_timer->start();
        }
        pollOnce();
    }

    void stopPolling() {
        if (m_timer && m_timer->isActive()) {
            m_timer->stop();
        }
        for (QNetworkReply* reply : std::as_const(m_activeReplies)) {
            if (reply) {
                reply->disconnect(this);
                reply->abort();
                reply->deleteLater();
            }
        }
        m_activeReplies.clear();
        m_pendingResults.clear();
        m_expectedReplies = 0;
    }

    void syncServers(const std::vector<ServerInfo>& servers) {
        m_currentServers = servers;
    }

    void pollOnce() {
        ensureInitialized();

        if (m_currentServers.empty()) {
            emit pollCompleted({});
            return;
        }

        for (QNetworkReply* oldReply : std::as_const(m_activeReplies)) {
            if (oldReply) {
                oldReply->disconnect(this);
                oldReply->abort();
                oldReply->deleteLater();
            }
        }
        m_activeReplies.clear();
        m_pendingResults.clear();
        m_expectedReplies = static_cast<int>(m_currentServers.size());

        for (size_t i = 0; i < m_currentServers.size(); ++i) {
            const ServerInfo& baseSrv = m_currentServers[i];
            const QUrl url(
                QString("http://%1:%2/api/status")
                    .arg(QString::fromStdString(baseSrv.hostname))
                    .arg(baseSrv.port)
            );

            QNetworkRequest request(url);
            request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
            request.setTransferTimeout(1500);

            QNetworkReply* reply = m_nam->get(request);
            m_activeReplies.insert(reply);

            connect(reply, &QNetworkReply::finished, this, [this, reply, i]() {
                handleServerReply(reply, i);
            });
        }
    }

signals:
    void pollCompleted(const std::vector<ServerInfo>& updatedServers);

private:
    void ensureInitialized() {
        if (!m_nam) {
            m_nam = new QNetworkAccessManager(this);
            m_nam->setTransferTimeout(1500);
        }
        if (!m_timer) {
            m_timer = new QTimer(this);
            connect(m_timer, &QTimer::timeout, this, &ServerPollWorker::pollOnce);
        }
    }

    static ServerState parseStateString(const QString& rawState, ServerState fallback) {
        const QString s = rawState.trimmed().toLower();
        if (s == "wiping") {
            return ServerState::Wiping;
        }
        if (s == "swap" || s == "ready" || s == "swap_ready") {
            return ServerState::Swap;
        }
        if (s == "idle") {
            return ServerState::Idle;
        }
        return fallback;
    }

    ServerInfo parseServerJson(const ServerInfo& fallback, const QByteArray& payload) const {
        ServerInfo out = fallback;

        QJsonParseError parseError{};
        const QJsonDocument doc = QJsonDocument::fromJson(payload, &parseError);
        if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
            out.detail = fallback.hostname + " | Invalid JSON status response";
            return out;
        }

        const QJsonObject root = doc.object();
        if (root.contains("hostname") && root["hostname"].isString()) {
            out.hostname = root["hostname"].toString().toStdString();
        }
        if (root.contains("uuid") && root["uuid"].isString()) {
            out.uuid = root["uuid"].toString().toStdString();
        }
        if (root.contains("serial") && root["serial"].isString()) {
            out.serial = root["serial"].toString().toStdString();
        }
        if (root.contains("wipe_progress_pct")) {
            out.wipeProgressPct = std::clamp(root["wipe_progress_pct"].toInt(out.wipeProgressPct), 0, 100);
        }
        if (root.contains("state") && root["state"].isString()) {
            out.state = parseStateString(root["state"].toString(), out.state);
        }

        int wipingCount = 0;
        int okCount = 0;
        int failCount = 0;
        std::vector<DriveEntry> parsedDrives;

        if (root.contains("drives") && root["drives"].isArray()) {
            const QJsonArray arr = root["drives"].toArray();
            parsedDrives.reserve(static_cast<size_t>(arr.size()));

            for (const QJsonValue& val : arr) {
                if (!val.isObject()) {
                    continue;
                }
                const QJsonObject dObj = val.toObject();
                DriveEntry entry;
                entry.bay = dObj.value("bay").toString("Bay ??").toStdString();
                entry.size = dObj.value("size").toString("?").toStdString();
                entry.model = dObj.value("model").toString("Unknown").toStdString();
                entry.serial = dObj.value("serial").toString("N/A").toStdString();
                entry.status = dObj.value("status").toString("Idle").toStdString();

                const QString statusLower = QString::fromStdString(entry.status).toLower();
                if (statusLower.contains("wiping")) {
                    ++wipingCount;
                } else if (statusLower.contains("fail")) {
                    ++failCount;
                } else if (statusLower.contains("ready") || statusLower.contains("succeeded") || statusLower.contains("ok")) {
                    ++okCount;
                }

                parsedDrives.push_back(std::move(entry));
            }
        }

        out.drivesWiping = root.contains("drives_wiping") ? root["drives_wiping"].toInt(wipingCount) : wipingCount;
        out.drivesReadySucceeded = root.contains("drives_ready_ok") ? root["drives_ready_ok"].toInt(okCount) : okCount;
        out.drivesReadyFailed = root.contains("drives_ready_failed") ? root["drives_ready_failed"].toInt(failCount) : failCount;
        out.drives = std::move(parsedDrives);
        out.detail = formatServerDetail(out);
        return out;
    }

    void handleServerReply(QNetworkReply* reply, size_t serverIdx) {
        if (!reply) {
            return;
        }

        m_activeReplies.remove(reply);

        if (serverIdx < m_currentServers.size()) {
            ServerInfo updated = m_currentServers[serverIdx];
            if (reply->error() == QNetworkReply::NoError) {
                const QByteArray body = reply->readAll();
                updated = parseServerJson(updated, body);
            } else {
                updated.state = ServerState::Idle;
                updated.detail = updated.hostname + " | Poll error: " + reply->errorString().toStdString();
            }
            m_pendingResults[serverIdx] = std::move(updated);
        }

        reply->deleteLater();

        if (static_cast<int>(m_pendingResults.size()) >= m_expectedReplies) {
            std::vector<ServerInfo> ordered;
            ordered.reserve(m_pendingResults.size());
            for (const auto& [idx, info] : m_pendingResults) {
                Q_UNUSED(idx);
                ordered.push_back(info);
            }
            m_pendingResults.clear();
            m_expectedReplies = 0;
            emit pollCompleted(ordered);
        }
    }

    QNetworkAccessManager* m_nam = nullptr;
    QTimer* m_timer = nullptr;
    std::vector<ServerInfo> m_currentServers;
    QSet<QNetworkReply*> m_activeReplies;
    std::map<size_t, ServerInfo> m_pendingResults;
    int m_expectedReplies = 0;
};

class StatusTooltipPopup : public QWidget {
    Q_OBJECT

public:
    explicit StatusTooltipPopup(QWidget* parent = nullptr)
        : QWidget(parent, Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus) {
        setAttribute(Qt::WA_ShowWithoutActivating, true);
        setAttribute(Qt::WA_TranslucentBackground, true);

        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(20, 16, 20, 16);
        layout->setSpacing(6);

        m_label = new QLabel(this);
        m_label->setTextFormat(Qt::PlainText);
        m_label->setTextInteractionFlags(Qt::TextSelectableByMouse);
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

    void setPinnedStyle(bool pinned) {
        m_pinned = pinned;
        update();
    }

    void showConnectedToRect(const ServerInfo& info, const QRect& globalCellRect, bool pinned) {
        m_pinned = pinned;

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

protected:
    void paintEvent(QPaintEvent*) override {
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

private:
    enum class PointerSide {
        None,
        Left,
        Right,
        Top,
        Bottom
    };

    QLabel* m_label = nullptr;
    PointerSide m_pointerSide = PointerSide::None;
    QPoint m_pointerAnchor;
    bool m_pinned = false;
};

class ServerCell : public QLabel {
    Q_OBJECT

public:
    explicit ServerCell(const ServerInfo& server, QWidget* parent = nullptr)
        : QLabel(parent),
          m_info(server),
          m_swapBg(QColor(styleForState(ServerState::Swap).bg)) {
        setAlignment(Qt::AlignCenter);
        setMinimumSize(90, 56);
        setCursor(Qt::PointingHandCursor);
        applyStyle();
    }

    const ServerInfo& info() const { return m_info; }
    QString serverName() const { return QString::fromStdString(m_info.name); }
    ServerState state() const { return m_info.state; }

    void setSelected(bool selected) {
        if (m_selected != selected) {
            m_selected = selected;
            applyStyle();
        }
    }

    void setSwapBgColor(const QColor& color) {
        if (m_info.state == ServerState::Swap) {
            m_swapBg = color;
            applyStyle();
        }
    }

    void updateInfo(const ServerInfo& newInfo) {
        m_info = newInfo;
        if (m_info.state == ServerState::Swap && !m_swapBg.isValid()) {
            m_swapBg = QColor(styleForState(ServerState::Swap).bg);
        }
        applyStyle();
        emit statusChanged(serverName());
    }

    QRect globalCellRect() const {
        return QRect(mapToGlobal(QPoint(0, 0)), size());
    }

signals:
    void selected(const QString& name);
    void statusChanged(const QString& name);
    void hovered(const QString& name, const QRect& globalRect);
    void hoverLeft(const QString& name);

protected:
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            emit selected(serverName());
        }
        QLabel::mousePressEvent(event);
    }

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    void enterEvent(QEnterEvent* event) override {
#else
    void enterEvent(QEvent* event) override {
#endif
        emit hovered(serverName(), globalCellRect());
        QLabel::enterEvent(event);
    }

    void leaveEvent(QEvent* event) override {
        emit hoverLeft(serverName());
        QLabel::leaveEvent(event);
    }

private:
    void applyStyle() {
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

    ServerInfo m_info;
    QColor m_swapBg;
    bool m_selected = false;
};

class MonitorWindow : public QMainWindow {
    Q_OBJECT

public:
    MonitorWindow(
        const std::vector<ServerInfo>& servers,
        const QString& initialConfigPath,
        int columns = 10,
        QWidget* parent = nullptr
    )
        : QMainWindow(parent),
          m_columns(std::max(1, columns)),
          m_serversConfigPath(initialConfigPath.trimmed().isEmpty() ? defaultServersConfigPath() : initialConfigPath.trimmed()) {
        qRegisterMetaType<ServerInfo>("ServerInfo");
        qRegisterMetaType<std::vector<ServerInfo>>("std::vector<ServerInfo>");

        QSettings settings;
        m_flashSwapServers = settings.value("preferences/flash_swap_servers", true).toBool();

        setWindowTitle("Hotplug Nwipe Manager Monitor");

        QMenu* fileMenu = menuBar()->addMenu("&File");
        QAction* manageServersAction = fileMenu->addAction("&Manage Servers...");
        connect(manageServersAction, &QAction::triggered, this, &MonitorWindow::openManageServersDialog);

        QAction* preferencesAction = fileMenu->addAction("&Preferences...");
        connect(preferencesAction, &QAction::triggered, this, &MonitorWindow::openPreferencesDialog);

        m_tooltipPopup = new StatusTooltipPopup(this);

        if (qApp) {
            connect(qApp, &QApplication::applicationStateChanged, this, &MonitorWindow::onApplicationStateChanged);
        }

        auto* toolbar = addToolBar("Controls");
        toolbar->setMovable(false);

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

        m_wipingCountLabel = new QLabel("Wiping: 0", summaryFrame);
        m_wipingCountLabel->setStyleSheet("color: #4ade80; font-weight: bold; border: none; background: transparent;");

        m_idleCountLabel = new QLabel("Idle: 0", summaryFrame);
        m_idleCountLabel->setStyleSheet("color: #cbd5e1; font-weight: bold; border: none; background: transparent;");

        m_swapCountLabel = new QLabel("Swap Ready: 0", summaryFrame);
        m_swapCountLabel->setStyleSheet("color: #f87171; font-weight: bold; border: none; background: transparent;");

        m_totalCountLabel = new QLabel("Total Servers: 0", summaryFrame);
        m_totalCountLabel->setStyleSheet("color: #94a3b8; border: none; background: transparent;");

        summaryLayout->addWidget(m_wipingCountLabel);
        summaryLayout->addWidget(m_idleCountLabel);
        summaryLayout->addWidget(m_swapCountLabel);
        summaryLayout->addStretch(1);
        summaryLayout->addWidget(m_totalCountLabel);

        rootLayout->addWidget(summaryFrame);

        m_gridContainer = new QWidget(central);
        m_gridLayout = new QGridLayout(m_gridContainer);
        m_gridLayout->setSpacing(6);
        m_gridLayout->setContentsMargins(0, 0, 0, 0);
        rootLayout->addWidget(m_gridContainer, 1);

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

        m_pulseClock.start();
        m_pulseTimer = new QTimer(this);
        m_pulseTimer->setInterval(40);
        connect(m_pulseTimer, &QTimer::timeout, this, &MonitorWindow::updateSwapPulse);
        m_pulseTimer->start();

        rebuildServerGrid(servers);
        updatePollingStateForHosts();
    }

    ~MonitorWindow() override {
        if (m_pollThread) {
            QMetaObject::invokeMethod(m_pollWorker, "stopPolling", Qt::BlockingQueuedConnection);
            m_pollThread->quit();
            m_pollThread->wait();
        }
    }

signals:
    void startBackgroundPolling(int intervalMs);
    void stopBackgroundPolling();
    void triggerImmediatePoll();
    void pushServersToWorker(const std::vector<ServerInfo>& servers);

protected:
    void keyPressEvent(QKeyEvent* event) override {
        if (event->key() == Qt::Key_Escape && m_pinTooltipAction->isChecked()) {
            m_pinTooltipAction->setChecked(false);
            return;
        }
        QMainWindow::keyPressEvent(event);
    }

    void changeEvent(QEvent* event) override {
        QMainWindow::changeEvent(event);
        if (event && event->type() == QEvent::WindowStateChange) {
            if (isMinimized()) {
                m_tooltipPopup->hide();
            } else if (isActiveWindow()) {
                restorePinnedTooltipIfNeeded();
            }
        }
    }

    void moveEvent(QMoveEvent* event) override {
        QMainWindow::moveEvent(event);
        repositionPinnedTooltipIfNeeded();
    }

    void resizeEvent(QResizeEvent* event) override {
        QMainWindow::resizeEvent(event);
        repositionPinnedTooltipIfNeeded();
    }

private slots:
    void onApplicationStateChanged(Qt::ApplicationState state) {
        if (state != Qt::ApplicationActive) {
            m_tooltipPopup->hide();
        } else if (!isMinimized()) {
            restorePinnedTooltipIfNeeded();
        }
    }

    void openManageServersDialog() {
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

    void openPreferencesDialog() {
        PreferencesDialog dlg(m_flashSwapServers, this);
        if (dlg.exec() == QDialog::Accepted) {
            m_flashSwapServers = dlg.flashSwapServers();
            QSettings settings;
            settings.setValue("preferences/flash_swap_servers", m_flashSwapServers);
            applySwapColorState();
        }
    }

    void onCellSelected(const QString& name) {
        m_selectedName = name;
        const bool hasSelection = !m_selectedName.isEmpty();
        m_pinTooltipAction->setEnabled(hasSelection || !m_hoveredName.isEmpty());

        for (ServerCell* cell : m_cellOrder) {
            cell->setSelected(cell->serverName() == m_selectedName);
        }
        refreshDetailBar();

        if (m_pinTooltipAction->isChecked()) {
            m_pinnedName = m_selectedName;
            showPopupForServer(m_pinnedName);
        }
    }

    void onCellStatusChanged(const QString& name) {
        if (name == m_selectedName) {
            refreshDetailBar();
        }
        const QString activePopupTarget = m_pinTooltipAction->isChecked() ? m_pinnedName : m_hoveredName;
        if (!activePopupTarget.isEmpty() && name == activePopupTarget && m_tooltipPopup->isVisible()) {
            showPopupForServer(activePopupTarget);
        }
    }

    void onCellHovered(const QString& name, const QRect& globalRect) {
        Q_UNUSED(globalRect);
        m_hoveredName = name;
        m_pinTooltipAction->setEnabled(!m_selectedName.isEmpty() || !m_hoveredName.isEmpty());

        if (!m_pinTooltipAction->isChecked() && isActiveWindow() && !isMinimized()) {
            showPopupForServer(name);
        }
    }

    void onCellHoverLeft(const QString& name) {
        if (m_hoveredName == name) {
            m_hoveredName.clear();
        }
        if (!m_pinTooltipAction->isChecked() && m_hoveredName.isEmpty()) {
            m_tooltipPopup->hide();
        }
    }

    void onPinTooltipToggled(bool checked) {
        if (checked) {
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

    void onPollToggleChanged(bool checked) {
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

    void requestImmediatePoll() {
        if (!m_cellOrder.empty()) {
            emit triggerImmediatePoll();
        }
    }

    void onPollCompleted(const std::vector<ServerInfo>& updatedServers) {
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

    void updateSwapPulse() {
        if (!m_flashSwapServers) {
            return;
        }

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

private:
    void updatePollingStateForHosts() {
        if (m_cellOrder.empty()) {
            emit stopBackgroundPolling();
            return;
        }
        if (m_pollToggleAction && m_pollToggleAction->isChecked()) {
            m_pollToggleAction->setText("Polling: ON (2s)");
            emit startBackgroundPolling(kDefaultPollIntervalMs);
        }
    }

    void rebuildServerGrid(const std::vector<ServerInfo>& servers) {
        m_tooltipPopup->hide();
        m_hoveredName.clear();
        m_pinnedName.clear();
        m_pinTooltipAction->setChecked(false);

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

    void applySwapColorState() {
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

    void showPopupForServer(const QString& name) {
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

    void restorePinnedTooltipIfNeeded() {
        if (m_pinTooltipAction && m_pinTooltipAction->isChecked() && !m_pinnedName.isEmpty() && !isMinimized() && isActiveWindow()) {
            showPopupForServer(m_pinnedName);
        }
    }

    void repositionPinnedTooltipIfNeeded() {
        if (m_pinTooltipAction && m_pinTooltipAction->isChecked() && !m_pinnedName.isEmpty() && m_tooltipPopup->isVisible()) {
            showPopupForServer(m_pinnedName);
        }
    }

    void refreshSummaryCounts() {
        int wiping = 0;
        int idle = 0;
        int swap = 0;

        for (const ServerCell* cell : m_cellOrder) {
            if (!cell) {
                continue;
            }
            switch (cell->state()) {
                case ServerState::Wiping:
                    ++wiping;
                    break;
                case ServerState::Idle:
                    ++idle;
                    break;
                case ServerState::Swap:
                    ++swap;
                    break;
            }
        }

        m_wipingCountLabel->setText(QString("Wiping: %1").arg(wiping));
        m_idleCountLabel->setText(QString("Idle: %1").arg(idle));
        m_swapCountLabel->setText(QString("Swap Ready: %1").arg(swap));
    }

    void syncWorkerSnapshot() {
        std::vector<ServerInfo> snapshot;
        snapshot.reserve(m_cellOrder.size());
        for (const ServerCell* cell : m_cellOrder) {
            if (cell) {
                snapshot.push_back(cell->info());
            }
        }
        emit pushServersToWorker(snapshot);
    }

    void refreshDetailBar() {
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

#include "main.moc"

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName("ShredOS");
    QCoreApplication::setApplicationName("NwipeMonitor");

    const QString initialConfigPath = resolveInitialServersConfigPath();
    bool loadedFromConfig = false;
    std::vector<ServerInfo> servers = loadServersConfigFile(initialConfigPath, &loadedFromConfig);
    if (!loadedFromConfig) {
        servers.clear();
    }

    MonitorWindow window(servers, initialConfigPath, 10);
    window.resize(1040, 540);
    window.show();

    return app.exec();
}
