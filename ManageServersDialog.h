#pragma once

#include "ServerModel.h"
#include <QDialog>
#include <QQueue>
#include <QSet>
#include <QString>
#include <vector>

class QLabel;
class QLineEdit;
class QListWidget;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QTcpSocket;

class ManageServersDialog : public QDialog {
    Q_OBJECT

public:
    explicit ManageServersDialog(
        const std::vector<ServerInfo>& currentServers,
        const QString& configPath,
        QWidget* parent = nullptr
    );
    ~ManageServersDialog() override;

    std::vector<ServerInfo> servers() const;
    QString configPath() const;

private slots:
    void onBrowseConfig();
    void onLoadConfig();
    void onSaveConfig();
    void onAddServer();
    void onRemoveSelected();
    void onStartSubnetScan();

private:
    static bool responseMatchesNwipeManager(const QString& text);
    void clearScanQueue();
    void launchNextScanProbes();
    void finishSingleProbe(QTcpSocket* sock, const QString& ip, bool isNwipeManager);
    void refreshListWidget();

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
