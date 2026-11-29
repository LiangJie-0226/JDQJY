/**
 * @file TcpLink.h
 * @brief Qt侧多客户端TCP服务端链路。
 *
 * 本类监听单一端口，可同时接受多个嵌入式客户端连接，每个客户端维护
 * 独立的 QTcpSocket，不解析 BACP，不发送旧 Frame 心跳，也不执行任何
 * 继电器测试动作。连接、断开与数据信号均携带 socket 指针以便上层区分。
 */
#ifndef TCPLINK_H
#define TCPLINK_H

#include "LinkBase.h"
#include <QTcpServer>
#include <QTcpSocket>
#include <QMap>
#include <QSet>

class TcpLink final : public LinkBase
{
    Q_OBJECT
public:
    /** @brief 创建尚未开始监听的TCP服务端链路。 */
    explicit TcpLink(QObject *parent = nullptr);
    /** @brief 停止监听并关闭所有嵌入式客户端连接。 */
    ~TcpLink() override;

    /** @brief 在全部IPv4网卡上开始监听配置端口。 */
    bool open() override;
    /** @brief 停止监听并断开所有客户端。 */
    void close() override;
    /** @brief 返回是否有任意嵌入式客户端处于已连接状态。 */
    bool isOpen() const override;
    /** @brief 向指定嵌入式客户端异步写入原始字节。 */
    bool write(QTcpSocket *socket, const QByteArray &data) override;

    /** @brief 设置本机监听端口；必须在open之前调用。 */
    void setListenPort(quint16 port);
    /** @brief 返回服务端是否已经成功进入监听状态。 */
    bool isListening() const;
    /** @brief 返回当前实际监听端口，未监听时返回配置端口。 */
    quint16 listenPort() const;
    void setReceptionCreditEnabled(bool enabled);
    void setReceptionPaused(bool paused);
    void acknowledgeReceived(QTcpSocket *socket);

signals:
    /** @brief 从通信线程上报监听状态，端口为0表示未监听。 */
    void listeningChanged(bool listening, quint16 port);
    /** @brief 新的嵌入式客户端已连接，携带其socket指针。 */
    void clientConnected(QTcpSocket *socket);
    /** @brief 指定的嵌入式客户端已断开，携带其socket指针。 */
    void clientDisconnected(QTcpSocket *socket);
    /** @brief 指定客户端到达原始字节，携带其socket指针。 */
    void clientDataReceived(QTcpSocket *socket, const QByteArray &data);
    /** @brief 指定客户端套接字错误，携带其socket指针。 */
    void clientError(QTcpSocket *socket, const QString &message);

private slots:
    /** @brief 接收新连接并保留所有嵌入式客户端。 */
    void onNewConnection();
    /** @brief 读取指定客户端到达的全部原始字节。 */
    void onReadyRead();
    /** @brief 指定客户端断开时清理套接字并通知上层。 */
    void onSocketDisconnected();
    /** @brief 把客户端套接字错误转换为统一链路错误信号。 */
    void onSocketError(QAbstractSocket::SocketError error);

private:
    /** @brief 关闭并延迟释放指定客户端套接字。 */
    void releaseClient(QTcpSocket *socket);
    void deliverReceived(QTcpSocket *socket);
    bool m_receptionCredit = false;
    bool m_receptionPaused = false;
    QSet<QTcpSocket*> m_pendingDelivery;

    QTcpServer *m_server = nullptr;        ///< Qt TCP监听器，生命周期跟随本对象。
    QMap<QTcpSocket *, int> m_clients;      ///< 当前所有嵌入式客户端及其连接序号。
    quint16 m_port = 6000U;                ///< 与嵌入式APP_NET_TCP_REMOTE_PORT一致。
};

#endif // TCPLINK_H
