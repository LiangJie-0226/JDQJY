#ifndef TCPLINK_H
#define TCPLINK_H

/* 引入项目统一通信链路抽象。 */
#include "LinkBase.h"
/* QTcpServer负责监听端口并接收嵌入式客户端连接。 */
#include <QTcpServer>
/* QTcpSocket负责已建立连接上的异步收发。 */
#include <QTcpSocket>

/**
 * @file TcpLink.h
 * @brief Qt侧单连接TCP服务端链路。
 *
 * 本类只负责监听、接受一个嵌入式客户端以及传输原始字节，不解析BACP，
 * 不发送旧Frame心跳，也不执行任何继电器测试动作。
 */
class TcpLink final : public LinkBase
{
    Q_OBJECT
public:
    /** @brief 创建尚未开始监听的TCP服务端链路。 */
    explicit TcpLink(QObject *parent = nullptr);
    /** @brief 停止监听并关闭当前嵌入式客户端连接。 */
    ~TcpLink() override;

    /** @brief 在全部IPv4网卡上开始监听配置端口。 */
    bool open() override;
    /** @brief 停止监听并断开当前客户端。 */
    void close() override;
    /** @brief 返回当前是否已经接受一个有效客户端连接。 */
    bool isOpen() const override;
    /** @brief 向当前嵌入式客户端异步写入原始字节。 */
    bool write(const QByteArray &data) override;

    /** @brief 设置本机监听端口；必须在open之前调用。 */
    void setListenPort(quint16 port);
    /** @brief 返回服务端是否已经成功进入监听状态。 */
    bool isListening() const;
    /** @brief 返回当前实际监听端口，未监听时返回配置端口。 */
    quint16 listenPort() const;

private slots:
    /** @brief 接收新连接，并确保同一时刻只保留一个嵌入式客户端。 */
    void onNewConnection();
    /** @brief 读取当前客户端到达的全部原始字节。 */
    void onReadyRead();
    /** @brief 当前客户端断开时清理套接字并通知上层。 */
    void onSocketDisconnected();
    /** @brief 把客户端套接字错误转换为统一链路错误信号。 */
    void onSocketError(QAbstractSocket::SocketError error);
    /** @brief 把监听错误转换为统一链路错误信号。 */
    void onServerError(QAbstractSocket::SocketError error);

private:
    /** @brief 关闭并延迟释放当前客户端套接字。 */
    void releaseClient();

    QTcpServer *m_server = nullptr; ///< Qt TCP监听器，生命周期跟随本对象。
    QTcpSocket *m_socket = nullptr; ///< 当前唯一嵌入式客户端连接。
    quint16 m_port = 6000U;         ///< 与嵌入式APP_NET_TCP_REMOTE_PORT一致。
};

#endif // TCPLINK_H
