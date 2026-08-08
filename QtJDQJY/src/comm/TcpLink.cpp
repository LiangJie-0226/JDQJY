/**
 * @file TcpLink.cpp
 * @brief TcpLink 实现：单连接 TCP 服务端的监听、收发与客户端生命周期管理。
 */

/* 引入Qt侧TCP服务端链路声明。 */
#include "TcpLink.h"

/** @brief 创建监听器并绑定其连接和错误通知。 */
TcpLink::TcpLink(QObject *parent)
    : LinkBase(parent)
    , m_server(new QTcpServer(this))
{
    /* 新客户端到达后由本类接管套接字。 */
    connect(m_server, &QTcpServer::newConnection,
            this, &TcpLink::onNewConnection);
    /* 监听器错误统一上报给DeviceConnectionService和界面。 */
    connect(m_server, &QTcpServer::acceptError,
            this, &TcpLink::onServerError);
}

/** @brief 析构前确保监听端口和客户端套接字均已关闭。 */
TcpLink::~TcpLink()
{
    close();
}

/** @brief 在全部IPv4网卡上开始监听嵌入式客户端。 */
bool TcpLink::open()
{
    /* 已经监听时不重复绑定端口。 */
    if (m_server->isListening())
        return true;

    /* AnyIPv4允许嵌入式通过上位机192.168.111.100网卡接入。 */
    if (!m_server->listen(QHostAddress::AnyIPv4, m_port)) {
        emit errorOccurred(QStringLiteral("TCP服务端监听失败：%1")
                               .arg(m_server->errorString()));
        return false;
    }

    /* listen成功仅表示服务端就绪，connected要等嵌入式真正接入后发射。 */
    return true;
}

/** @brief 停止监听并释放当前客户端连接。 */
void TcpLink::close()
{
    /* 先关闭客户端，避免监听器关闭后仍保留旧连接。 */
    releaseClient();
    /* 释放6000端口，使应用重启监听时能够重新绑定。 */
    if (m_server->isListening())
        m_server->close();
}

/** @brief 判断嵌入式客户端是否处于已连接状态。 */
bool TcpLink::isOpen() const
{
    return m_socket != nullptr
           && m_socket->state() == QAbstractSocket::ConnectedState;
}

/** @brief 非阻塞写入当前客户端套接字。 */
bool TcpLink::write(const QByteArray &data)
{
    /* 空负载或尚无嵌入式连接时拒绝发送。 */
    if (!isOpen() || data.isEmpty())
        return false;

    /* QTcpSocket自行异步刷新缓冲区，不在通信线程内阻塞等待。 */
    return m_socket->write(data) == data.size();
}

/** @brief 保存服务端监听端口。 */
void TcpLink::setListenPort(quint16 port)
{
    /* 端口0不是本项目允许的固定监听配置。 */
    if (port != 0U)
        m_port = port;
}

/** @brief 查询监听器是否已经绑定端口。 */
bool TcpLink::isListening() const
{
    return m_server->isListening();
}

/** @brief 返回实际或预配置的监听端口。 */
quint16 TcpLink::listenPort() const
{
    return m_server->isListening() ? m_server->serverPort() : m_port;
}

/** @brief 接收最新客户端，并关闭可能存在的旧客户端。 */
void TcpLink::onNewConnection()
{
    /* 逐个取出积压连接；最终保留最近到达的一个客户端。 */
    while (m_server->hasPendingConnections()) {
        QTcpSocket *nextSocket = m_server->nextPendingConnection();
        /* 防御性检查Qt返回的连接对象。 */
        if (nextSocket == nullptr)
            continue;

        /* 当前版本只服务一块嵌入式板，新连接替换旧连接。 */
        releaseClient();
        m_socket = nextSocket;
        /* 原始字节到达后直接转发给上层流式解析器。 */
        connect(m_socket, &QTcpSocket::readyRead,
                this, &TcpLink::onReadyRead);
        /* 对端正常断开后恢复等待下一次自动重连。 */
        connect(m_socket, &QTcpSocket::disconnected,
                this, &TcpLink::onSocketDisconnected);
        /* 套接字异常统一转换为链路错误。 */
        connect(m_socket, &QAbstractSocket::errorOccurred,
                this, &TcpLink::onSocketError);
        /* 此时TCP三次握手已完成，可以通知业务层“设备在线”。 */
        emit connected();
    }
}

/** @brief 转发当前套接字中的全部可用字节。 */
void TcpLink::onReadyRead()
{
    if (m_socket != nullptr)
        emit dataReceived(m_socket->readAll());
}

/** @brief 清理已断开的客户端并通知上层。 */
void TcpLink::onSocketDisconnected()
{
    /* 保存发送者，避免releaseClient再次操作已断开的连接。 */
    QTcpSocket *closedSocket = qobject_cast<QTcpSocket *>(sender());
    /* 只有当前活动连接断开才改变链路状态。 */
    if (closedSocket == m_socket) {
        m_socket = nullptr;
        closedSocket->deleteLater();
        emit disconnected();
    }
}

/** @brief 上报当前客户端的网络错误。 */
void TcpLink::onSocketError(QAbstractSocket::SocketError error)
{
    Q_UNUSED(error)
    /* sender可能已进入销毁流程，因此先做类型和空指针检查。 */
    QTcpSocket *socket = qobject_cast<QTcpSocket *>(sender());
    if (socket != nullptr)
        emit errorOccurred(QStringLiteral("TCP客户端错误：%1").arg(socket->errorString()));
}

/** @brief 上报监听器的accept错误。 */
void TcpLink::onServerError(QAbstractSocket::SocketError error)
{
    Q_UNUSED(error)
    emit errorOccurred(QStringLiteral("TCP服务端错误：%1").arg(m_server->errorString()));
}

/** @brief 主动关闭并回收当前客户端。 */
void TcpLink::releaseClient()
{
    /* 没有活动客户端时无需处理。 */
    if (m_socket == nullptr)
        return;

    /* 先断开本对象槽，避免主动关闭时重复进入断开回调。 */
    QObject::disconnect(m_socket, nullptr, this, nullptr);
    /* abort立即终止连接，适用于停止监听或新连接替换旧连接。 */
    m_socket->abort();
    /* 套接字属于当前通信线程，使用deleteLater安全回收。 */
    m_socket->deleteLater();
    m_socket = nullptr;
    /* 通知业务层当前设备已离线。 */
    emit disconnected();
}
