#include "DeviceConnectionService.h"
/* DeviceConnectionService.h已经包含此头，避免重复include发生宏冲突 */
#include "protocol/BacpHeartbeatCodec.h"
#include <QThread>
#include <QAbstractSocket>

/**
 * @file DeviceConnectionService.cpp
 * @brief DeviceConnectionService单服务端多客户端实现。
 *
 * 单一TCP服务端接收最多8个嵌入式客户端，每个客户端独立会话、独立codec，
 * 按心跳帧上报的设备号路由到槽位，信号全部携带slot。
 */

DeviceConnectionService::DeviceConnectionService(QObject *parent)
    : QObject(parent)
{
}

DeviceConnectionService::~DeviceConnectionService()
{
    stopAll();
}

bool DeviceConnectionService::startTcpServer(quint16 port)
{
    if (m_link != nullptr) {
        stopAll();
    }

    /* 通信线程承载所有TCP监听与套接字事件，避免阻塞UI。 */
    m_thread = new QThread(this);
    m_link = new TcpLink;
    m_link->setListenPort(port);
    m_link->moveToThread(m_thread);

    /* 链路信号统一携带socket指针，便于按客户端路由。 */
    connect(m_link, &TcpLink::clientConnected, this, &DeviceConnectionService::onClientConnected);
    connect(m_link, &TcpLink::clientDisconnected, this, &DeviceConnectionService::onClientDisconnected);
    connect(m_link, &TcpLink::clientDataReceived, this, &DeviceConnectionService::onClientDataReceived);
    connect(m_link, &TcpLink::errorOccurred, this, &DeviceConnectionService::onLinkError);

    connect(m_thread, &QThread::finished, m_link, &QObject::deleteLater);

    m_thread->start();

    /* 在通信线程中启动监听。 */
    QMetaObject::invokeMethod(m_link, &TcpLink::open, Qt::QueuedConnection);

    return true;
}

void DeviceConnectionService::stop()
{
    stopAll();
}

void DeviceConnectionService::stopAll()
{
    if (m_link != nullptr) {
        QMetaObject::invokeMethod(m_link, &TcpLink::close, Qt::BlockingQueuedConnection);
    }
    if (m_thread != nullptr) {
        m_thread->quit();
        m_thread->wait();
        m_thread->deleteLater();
        m_thread = nullptr;
    }
    m_link = nullptr;
    m_clients.clear();
    m_listenPort = 0U;
}

bool DeviceConnectionService::sendRawData(int slot, const QByteArray &data)
{
    if (m_link == nullptr)
        return false;
    /* 找到已识别为该slot的客户端，仅向它写入。 */
    for (auto it = m_clients.begin(); it != m_clients.end(); ++it) {
        if (it.value().slot == slot) {
            const bool ok = m_link->write(it.key(), data);
            if (ok)
                emit rawDataSent(slot, data);
            return ok;
        }
    }
    return false;
}

bool DeviceConnectionService::isListening() const
{
    return m_link != nullptr && m_link->isListening();
}

bool DeviceConnectionService::isConnected(int slot) const
{
    for (auto it = m_clients.begin(); it != m_clients.end(); ++it) {
        if (it.value().slot == slot)
            return it.value().connected;
    }
    return false;
}

quint16 DeviceConnectionService::listenPort() const
{
    return m_link != nullptr ? m_link->listenPort() : m_listenPort;
}

int DeviceConnectionService::slotOf(QTcpSocket *socket) const
{
    auto it = m_clients.find(socket);
    return it != m_clients.end() ? it.value().slot : -1;
}

void DeviceConnectionService::onClientConnected(QTcpSocket *socket)
{
    if (socket == nullptr)
        return;
    /* 新客户端尚未识别设备号，slot暂置-1，等待心跳帧解析。 */
    ClientSession session;
    session.slot = -1;
    session.connected = false;
    m_clients.insert(socket, session);
}

void DeviceConnectionService::onClientDisconnected(QTcpSocket *socket)
{
    if (socket == nullptr)
        return;
    const int slot = slotOf(socket);
    if (slot >= 0) {
        emit connectionStateChanged(slot, false);
    }
    m_clients.remove(socket);
}

void DeviceConnectionService::onClientDataReceived(QTcpSocket *socket, const QByteArray &data)
{
    auto it = m_clients.find(socket);
    if (it == m_clients.end())
        return;

    /* 用该客户端独立的codec解析并生成心跳应答。 */
    QByteArray ack = it.value().codec.process(data);
    if (!ack.isEmpty() && m_link != nullptr) {
        m_link->write(socket, ack);
    }

    /* 心跳帧可能首次携带设备号，识别后路由到对应槽位。 */
    const int parsedSlot = it.value().codec.takeSlot();
    if (parsedSlot >= 0 && it.value().slot != parsedSlot) {
        it.value().slot = parsedSlot;
        it.value().connected = true;
        emit connectionStateChanged(parsedSlot, true);
    }

    /* 转发原始业务数据，按当前已识别slot路由（未识别时以-1标记）。 */
    emit rawDataReceived(it.value().slot, data);
}

void DeviceConnectionService::onLinkError(const QString &message)
{
    emit errorOccurred(-1, message);
}
