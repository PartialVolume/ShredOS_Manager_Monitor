#pragma once

#include "ServerModel.h"
#include <QString>
#include <vector>

QString defaultServersConfigPath();
QString resolveInitialServersConfigPath();
bool saveServersConfigFile(const QString& filePath, const std::vector<ServerInfo>& servers);
std::vector<ServerInfo> loadServersConfigFile(const QString& filePath, bool* okOut = nullptr);
