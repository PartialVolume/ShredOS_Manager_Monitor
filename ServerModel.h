#pragma once

#include <QColor>
#include <QMetaType>
#include <string>
#include <vector>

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

StateStyle styleForState(ServerState state);
std::string formatServerDetail(const ServerInfo& info);
ServerInfo makeHostEntry(int index, const std::string& name, const std::string& hostname, int port);
QColor interpolateColor(const QColor& a, const QColor& b, double t);
