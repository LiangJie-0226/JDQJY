/** @file ToolServer.cpp @brief 面向下位机的TCP接入服务实现 */
#include "ToolServer.h"

ToolServer::ToolServer(QObject *parent)
    : QObject(parent)
{
    connect(&m_server, &QTcpServer::newConnection,
            this, &ToolServer::onNewConnection);
}

bool ToolServer::startListen(quint16 port)
{
    if (m_server.isListening()) {
        m_server.close();
    }
    dropCurrentClient();
    if (!m_server.listen(QHostAddress::AnyIPv4, port)) {
        return false;
    }
    return true;
}

void ToolServer::stopListen()
{
    if (m_server.isListening()) {
        m_server.close();
    }
    dropCurrentClient();
}

bool ToolServer::hasClient() const
{
    return (m_client != nullptr) &&
           (m_client->state() == QAbstractSocket::ConnectedState);
}

QString ToolServer::clientDescription() const
{
    if (!hasClient() || m_client == nullptr) {
        return QString();
    }
    return QStringLiteral("%1:%2")
        .arg(m_client->peerAddress().toString())
        .arg(m_client->peerPort());
}

bool ToolServer::sendFrame(const QByteArray &bytes)
{
    if (!hasClient()) {
        return false;
    }
    return (m_client->write(bytes) == bytes.size());
}

void ToolServer::onNewConnection()
{
    while (m_server.hasPendingConnections()) {
        QTcpSocket *socket = m_server.nextPendingConnection();
        if (m_client != nullptr) {
            /* 单客户端模型：新连接顶替旧连接，模拟下位机断电重连场景。 */
            dropCurrentClient();
        }
        m_client = socket;
        connect(m_client, &QTcpSocket::readyRead,
                this, &ToolServer::onSocketReadyRead);
        connect(m_client, &QTcpSocket::disconnected,
                this, &ToolServer::onSocketDisconnected);
        emit clientChanged(true, clientDescription());
    }
}

void ToolServer::onSocketReadyRead()
{
    if (m_client == nullptr) {
        return;
    }
    const QByteArray data = m_client->readAll();
    if (!data.isEmpty()) {
        emit rawDataReceived(data);
    }
}

void ToolServer::onSocketDisconnected()
{
    if (m_client == nullptr) {
        return;
    }
    /* 断开事件携带对端描述，供日志区分模拟器(127.0.0.1)与真实板卡。 */
    const QString description = QStringLiteral("%1:%2")
                                    .arg(m_client->peerAddress().toString())
                                    .arg(m_client->peerPort());
    m_client->deleteLater();
    m_client = nullptr;
    emit clientChanged(false, description);
}

void ToolServer::dropCurrentClient()
{
    if (m_client == nullptr) {
        return;
    }
    const QString description = QStringLiteral("%1:%2")
                                    .arg(m_client->peerAddress().toString())
                                    .arg(m_client->peerPort());
    m_client->disconnectFromHost();
    m_client->deleteLater();
    m_client = nullptr;
    emit clientChanged(false, description);
}
