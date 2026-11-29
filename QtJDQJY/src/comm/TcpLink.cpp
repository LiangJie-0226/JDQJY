#include "TcpLink.h"
#include <QAbstractSocket>
#include <QHostAddress>
#include <QTcpSocket>

/**
 * @file TcpLink.cpp
 * @brief TcpLink多客户端服务端链路实现。
 *
 * 监听单一端口接收多个嵌入式客户端，保留全部已连接socket，不解析协议。
 */

TcpLink::TcpLink(QObject *parent)
    : LinkBase(parent)
{
    m_server = new QTcpServer(this);
    /* 统一上报监听错误，不区分具体socket。 */
    connect(m_server, &QTcpServer::acceptError, this, [this](QAbstractSocket::SocketError) {
        emit errorOccurred(QStringLiteral("接受连接失败：%1").arg(m_server->errorString()));
    });
    connect(m_server, &QTcpServer::newConnection, this, &TcpLink::onNewConnection);
}

TcpLink::~TcpLink()
{
    close();
}

void TcpLink::setListenPort(quint16 port)
{
    m_port = port;
}

bool TcpLink::open()
{
    if (m_server->isListening()) {
        return true;
    }
    /* 在全部IPv4网卡上监听，方便嵌入式通过网线直连或交换机接入。 */
    if (!m_server->listen(QHostAddress::AnyIPv4, m_port)) {
        emit errorOccurred(QStringLiteral("监听失败：%1").arg(m_server->errorString()));
        return false;
    }
    emit listeningChanged(true, m_server->serverPort());
    return true;
}

void TcpLink::close()
{
    /* 先断开所有嵌入式客户端，再停止监听，避免悬挂socket。 */
    // disconnectFromHost() 可能同步发出 disconnected 并移除原容器中的条目。
    const auto sockets = m_clients.keys();
    for (auto *socket : sockets) {
        if (socket) {
            socket->disconnectFromHost();
            socket->deleteLater();
        }
    }
    m_clients.clear();
    m_pendingDelivery.clear();
    m_receptionPaused=false;
    if (m_server->isListening()) {
        m_server->close();
    }
    emit listeningChanged(false, 0U);
}

bool TcpLink::isOpen() const
{
    /* 多客户端链路只要有任一嵌入式连接即认为“打开”。 */
    return !m_clients.isEmpty();
}

bool TcpLink::write(QTcpSocket *socket, const QByteArray &data)
{
    if (socket == nullptr || m_clients.contains(socket) == false) {
        return false;
    }
    /* 仅写入目标socket，不影响其他嵌入式客户端。 */
    return socket->write(data) == data.size();
}

bool TcpLink::isListening() const
{
    return m_server->isListening();
}

quint16 TcpLink::listenPort() const
{
    return m_server->isListening() ? m_server->serverPort() : m_port;
}

void TcpLink::onNewConnection()
{
    /* 保留所有嵌入式客户端，不再用新连接替换旧连接。 */
    while (m_server->hasPendingConnections()) {
        QTcpSocket *socket = m_server->nextPendingConnection();
        if (socket == nullptr) {
            continue;
        }
        const int connIndex = m_clients.size();  /* 连接序号0..N-1，供上层预分配槽位。 */
        m_clients.insert(socket, connIndex);
        if(m_receptionCredit) socket->setReadBufferSize(65536);

        /* 把每个socket的多种信号集中连接到按socket区分的内部槽。 */
        connect(socket, &QTcpSocket::readyRead, this, &TcpLink::onReadyRead);
        connect(socket, &QTcpSocket::disconnected, this, &TcpLink::onSocketDisconnected);
        connect(socket, &QTcpSocket::errorOccurred, this, &TcpLink::onSocketError);

        /* 通知上层新的嵌入式客户端已接入。 */
        emit clientConnected(socket);
    }
}

void TcpLink::onReadyRead()
{
    auto *socket = qobject_cast<QTcpSocket *>(sender());
    if (socket == nullptr || m_clients.contains(socket) == false) {
        return;
    }
    deliverReceived(socket);
}

void TcpLink::onSocketDisconnected()
{
    auto *socket = qobject_cast<QTcpSocket *>(sender());
    if (socket == nullptr) {
        return;
    }
    emit clientDisconnected(socket);
    releaseClient(socket);
}

void TcpLink::onSocketError(QAbstractSocket::SocketError error)
{
    auto *socket = qobject_cast<QTcpSocket *>(sender());
    if (socket == nullptr) {
        return;
    }
    /* 连接被对端重置等错误直接触发断开清理。 */
    if (error != QAbstractSocket::RemoteHostClosedError) {
        emit clientError(socket, socket->errorString());
    }
    if (socket->state() == QAbstractSocket::UnconnectedState) {
        onSocketDisconnected();
    }
}

void TcpLink::releaseClient(QTcpSocket *socket)
{
    m_clients.remove(socket);
    m_pendingDelivery.remove(socket);
    socket->deleteLater();
}

void TcpLink::setReceptionCreditEnabled(bool enabled) { m_receptionCredit=enabled; }
void TcpLink::deliverReceived(QTcpSocket *socket)
{
    if(!m_clients.contains(socket) || m_receptionPaused || m_pendingDelivery.contains(socket) || !socket->bytesAvailable()) return;
    const auto data=m_receptionCredit ? socket->read(4096) : socket->readAll();
    if(data.isEmpty()) return;
    if(m_receptionCredit)m_pendingDelivery.insert(socket);
    emit clientDataReceived(socket,data);
}
void TcpLink::acknowledgeReceived(QTcpSocket *socket)
{
    if(!m_receptionCredit || !m_pendingDelivery.remove(socket)) return;
    deliverReceived(socket);
}
void TcpLink::setReceptionPaused(bool paused)
{
    m_receptionPaused=paused;
    if(!paused) for(auto *socket:m_clients.keys()) deliverReceived(socket);
}
