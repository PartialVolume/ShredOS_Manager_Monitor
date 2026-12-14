#pragma once

#include "ServerModel.h"
#include <QByteArray>
#include <QObject>
#include <QSet>
#include <QString>
#include <map>
#include <vector>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

class ServerPollWorker : public QObject {
    Q_OBJECT

public:
    explicit ServerPollWorker(QObject* parent = nullptr);

public slots:
    void startPolling(int intervalMs);
    void stopPolling();
    void syncServers(const std::vector<ServerInfo>& servers);
    void pollOnce();

signals:
    void pollCompleted(const std::vector<ServerInfo>& updatedServers);

private:
    void ensureInitialized();
    static ServerState parseStateString(const QString& rawState, ServerState fallback);
    ServerInfo parseServerJson(const ServerInfo& fallback, const QByteArray& payload) const;
    void handleServerReply(QNetworkReply* reply, size_t serverIdx);

    QNetworkAccessManager* m_nam = nullptr;
    QTimer* m_timer = nullptr;
    std::vector<ServerInfo> m_currentServers;
    QSet<QNetworkReply*> m_activeReplies;
    std::map<size_t, ServerInfo> m_pendingResults;
    int m_expectedReplies = 0;
};
