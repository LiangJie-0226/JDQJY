/**
 * @file DeviceManageView.h
 * @brief 设备管理视图：连接状态卡 + 网络配置 + 连接/断开 + 设备信息。
 *
 * 通过持有DeviceConnectionService，直接订阅连接状态和监听错误
 * 信号，并在 UI 上展示当前 IP/端口、连接耗时、心跳计数、设备 SN/HW/FW（待 GetInfo 实现）。
 */
#ifndef DEVICEMANAGEVIEW_H
#define DEVICEMANAGEVIEW_H

#include <QWidget>
#include <QDateTime>

class DeviceConnectionService;
class QSpinBox;
class QPushButton;
class QLabel;
class QTimer;

class DeviceManageView : public QWidget
{
    Q_OBJECT
public:
    explicit DeviceManageView(DeviceConnectionService *connection, QWidget *parent = nullptr);

private slots:
    void onConnectClicked();
    void onDisconnectClicked();
    /** @brief 显示Qt服务端是否已经进入监听状态。 */
    void onTcpServerStateChanged(bool listening, quint16 port);
    void onConnectionStateChanged(bool connected);
    void onErrorOccurred(const QString &msg);
    void tick();

private:
    void buildUi();
    void refreshStatusCard(bool connected);

    DeviceConnectionService *m_connection = nullptr;
    QDateTime m_connectedAt;

    // 连接配置
    QSpinBox  *m_portEdit = nullptr;
    QPushButton *m_btnConnect = nullptr;
    QPushButton *m_btnDisconnect = nullptr;
    bool m_listening = false; ///< true表示Qt正在等待嵌入式客户端接入。

    // 状态卡
    QLabel *m_lblState = nullptr;
    QLabel *m_lblEndpoint = nullptr;
    QLabel *m_lblUptime = nullptr;
    QLabel *m_lblErr = nullptr;

    QTimer *m_uptimeTimer = nullptr;
};

#endif // DEVICEMANAGEVIEW_H
