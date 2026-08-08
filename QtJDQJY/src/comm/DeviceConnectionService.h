#ifndef DEVICECONNECTIONSERVICE_H
#define DEVICECONNECTIONSERVICE_H

/* QObject提供连接状态信号和对象生命周期管理。 */
#include <QObject>
#include <QByteArray>
/* QString用于向界面上报可读的监听或套接字错误信息。 */
#include <QString>
#include "protocol/BacpHeartbeatCodec.h"

/* 前置声明底层链路，避免向界面暴露QTcpServer细节。 */
class LinkBase;
/* 前置声明通信线程。 */
class QThread;

/**
 * @file DeviceConnectionService.h
 * @brief Qt服务端连接管理服务。
 *
 * 本类只负责创建TCP服务端链路、管理通信线程以及报告监听和连接状态；
 * 内置 BacpHeartbeatCodec 自动应答嵌入式BACP心跳，不解析业务协议。
 */
class DeviceConnectionService final : public QObject
{
    Q_OBJECT
public:
    /** @brief 创建尚未启动监听的连接服务。 */
    explicit DeviceConnectionService(QObject *parent = nullptr);
    /** @brief 析构前停止监听并回收通信线程。 */
    ~DeviceConnectionService() override;

    /** @brief 启动Qt TCP服务端，监听成功不等于嵌入式已经连接。 */
    bool startTcpServer(quint16 port = 6000U);
    /** @brief 停止监听并断开当前嵌入式客户端。 */
    void stop();
    /** @brief 向当前已连接的嵌入式客户端发送原始二进制数据。 */
    bool sendRawData(const QByteArray &data);
    /** @brief 返回Qt TCP服务端是否正在监听。 */
    bool isListening() const { return m_listening; }
    /** @brief 返回嵌入式TCP客户端是否已经连接。 */
    bool isConnected() const { return m_connected; }
    /** @brief 返回当前监听端口，未监听时返回0。 */
    quint16 listenPort() const { return m_listenPort; }

signals:
    /** @brief TCP监听状态发生变化。 */
    void tcpServerStateChanged(bool listening, quint16 port);
    /** @brief 嵌入式客户端连接状态发生变化。 */
    void connectionStateChanged(bool connected);
    /** @brief 监听器或客户端套接字发生错误。 */
    void errorOccurred(const QString &message);
    /** @brief 收到嵌入式客户端发来的原始二进制数据，不做协议解析。 */
    void rawDataReceived(const QByteArray &data);
    /** @brief 原始二进制数据已经成功写入Qt套接字发送缓冲区。 */
    void rawDataSent(const QByteArray &data);

private slots:
    /** @brief 记录嵌入式客户端已经接入。 */
    void onConnected();
    /** @brief 记录嵌入式客户端已经离线。 */
    void onDisconnected();
    /** @brief 转发原始字节，并让独立协议层生成BACP心跳应答。 */
    void onRawDataReceived(const QByteArray &data);

private:
    LinkBase *m_link = nullptr; ///< 当前TCP服务端链路，运行在独立线程。
    QThread *m_thread = nullptr; ///< TCP监听和套接字事件线程。
    bool m_listening = false;   ///< 当前端口是否已成功监听。
    bool m_connected = false;   ///< 当前是否已有嵌入式客户端连接。
    quint16 m_listenPort = 0U;  ///< 当前实际监听端口。
    BacpHeartbeatCodec m_heartbeatCodec; ///< 不接触UI和socket的BACP心跳解析器。
};

#endif // DEVICECONNECTIONSERVICE_H
