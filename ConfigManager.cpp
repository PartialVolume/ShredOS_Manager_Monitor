#include "ConfigManager.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QStandardPaths>
#include <algorithm>

QString defaultServersConfigPath() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir().mkpath(dir);
    return dir + "/servers.json";
}

QString resolveInitialServersConfigPath() {
    QSettings settings;
    const QString savedPath = settings.value("config/servers_path").toString().trimmed();
    if (!savedPath.isEmpty()) {
        return savedPath;
    }
    return defaultServersConfigPath();
}

bool saveServersConfigFile(const QString& filePath, const std::vector<ServerInfo>& servers) {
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

std::vector<ServerInfo> loadServersConfigFile(const QString& filePath, bool* okOut) {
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
