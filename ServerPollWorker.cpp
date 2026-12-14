#include "ServerPollWorker.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>
#include <algorithm>
#include <utility>

ServerPollWorker::ServerPollWorker(QObject* parent)
    : QObject(parent) {}

void ServerPollWorker::startPolling(int intervalMs) {
    ensureInitialized();
    m_timer->setInterval(std::max(250, intervalMs));
    if (!m_timer->isActive()) {
        m_timer->start();
    }
    pollOnce();
}

void ServerPollWorker::stopPolling() {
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

void ServerPollWorker::syncServers(const std::vector<ServerInfo>& servers) {
    m_currentServers = servers;
}

void ServerPollWorker::pollOnce() {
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

void ServerPollWorker::ensureInitialized() {
    if (!m_nam) {
        m_nam = new QNetworkAccessManager(this);
        m_nam->setTransferTimeout(1500);
    }
    if (!m_timer) {
        m_timer = new QTimer(this);
        connect(m_timer, &QTimer::timeout, this, &ServerPollWorker::pollOnce);
    }
}

ServerState ServerPollWorker::parseStateString(const QString& rawState, ServerState fallback) {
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

ServerInfo ServerPollWorker::parseServerJson(const ServerInfo& fallback, const QByteArray& payload) const {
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

void ServerPollWorker::handleServerReply(QNetworkReply* reply, size_t serverIdx) {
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
