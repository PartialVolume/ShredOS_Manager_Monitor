#include "ConfigManager.h"
#include "MonitorWindow.h"
#include "ServerModel.h"

#include <QApplication>
#include <QCoreApplication>
#include <QString>
#include <vector>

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
