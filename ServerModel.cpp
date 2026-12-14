#include "ServerModel.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

StateStyle styleForState(ServerState state) {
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

std::string formatServerDetail(const ServerInfo& info) {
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

ServerInfo makeHostEntry(int index, const std::string& name, const std::string& hostname, int port) {
    ServerInfo info;
    info.index = index;
    info.name = name;
    info.hostname = hostname;
    info.port = port;
    info.state = ServerState::Idle;
    info.detail = formatServerDetail(info);
    return info;
}

QColor interpolateColor(const QColor& a, const QColor& b, double t) {
    const double clamped = std::clamp(t, 0.0, 1.0);
    const int r = static_cast<int>(std::lround(a.red() + (b.red() - a.red()) * clamped));
    const int g = static_cast<int>(std::lround(a.green() + (b.green() - a.green()) * clamped));
    const int bl = static_cast<int>(std::lround(a.blue() + (b.blue() - a.blue()) * clamped));
    return QColor(r, g, bl);
}
