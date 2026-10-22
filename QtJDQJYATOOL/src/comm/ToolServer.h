/** @file ToolServer.h @brief 面向下位机的TCP接入服务（工具侧服务端，端口6000） */
#pragma once

#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>

/**
 * @class ToolServer
 * @brief 在6000端口监听并接受下位机（EsJDQJY固件TCP客户端）连接，
 *        转发原始字节流与连接状态，发送工具侧命令帧。
 *
 *        只做链路管理，不解析任何协议字节；帧分流由上层（WaveformService/WaveformCodec）完成。
 *        单客户端模型：新连接到来时主动断开旧连接，保证下位机重连后总能恢复。
 */
class ToolServer : public QObject
{
    Q_OBJECT

public:
    explicit ToolServer(QObject *parent = nullptr);

    /**
     * @brief 启动TCP监听。
     * @param port 监听端口（默认6000，与继电器主程序服务端口一致）。
     * @return true=监听成功；false=端口被占用等失败。
     */
    bool startListen(quint16 port = 6000);

    /** @brief 停止监听并断开当前客户端。 */
    void stopListen();

    /** @brief 当前是否有已连接客户端。 */
    bool hasClient() const;

    /** @brief 当前客户端对端描述（如"192.168.1.100:5000"）；无连接返回空串。 */
    QString clientDescription() const;

    /**
     * @brief 向当前客户端发送命令帧字节。
     * @return true=已写入套接字；false=无连接或写入失败。
     */
    bool sendFrame(const QByteArray &bytes);

signals:
    /** @brief 收到客户端原始字节，由上层做帧分流与解码。 */
    void rawDataReceived(const QByteArray &data);

    /** @brief 客户端接入/断开；connected=false时description为空。 */
    void clientChanged(bool connected, const QString &description);

private slots:
    void onNewConnection();
    void onSocketReadyRead();
    void onSocketDisconnected();

private:
    void dropCurrentClient();

    QTcpServer m_server;      /**< 监听套接字。 */
    QTcpSocket *m_client = nullptr; /**< 当前客户端连接。 */
};
