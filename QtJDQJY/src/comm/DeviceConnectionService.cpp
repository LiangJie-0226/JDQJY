/**
 * @file DeviceConnectionService.cpp
 * @brief DeviceConnectionService 单服务端多客户端实现。
 *
 * 单一 TCP 服务端接收最多 8 个嵌入式客户端，每个客户端独立会话、独立 codec，
 * 按心跳帧上报的设备号路由到槽位，信号全部携带 slot。
 */
#include "DeviceConnectionService.h"
/* DeviceConnectionService.h已经包含此头，避免重复include发生宏冲突 */
#include "protocol/BacpHeartbeatCodec.h"
#include <QThread>
#include <QAbstractSocket>
#include <QDebug>

/** @brief 构造未启动监听的服务实例。 */
DeviceConnectionService::DeviceConnectionService(QObject *parent)
    : QObject(parent)
{
}

/** @brief 销毁前停止所有会话并回收通信线程。 */
DeviceConnectionService::~DeviceConnectionService()
{
    stopAll();
}

/** @brief 创建通信线程与 TcpLink，在指定端口启动 TCP 多客户端监听。 */
bool DeviceConnectionService::startTcpServer(quint16 port)
{
    if (m_link != nullptr) {
        stopAll();
    }

    /* 通信线程承载所有TCP监听与套接字事件，避免阻塞UI。 */
    m_thread = new QThread(this);
    m_link = new TcpLink; // 无 parent：需要 moveToThread(m_thread)，Qt 禁止有父对象的 QObject 跨线程迁移
    m_link->setListenPort(port);
    m_link->setReceptionCreditEnabled(true);
    m_link->moveToThread(m_thread);
    TcpLink *const source = m_link;
    connect(source, &TcpLink::listeningChanged, this,
            [this, source](bool listening, quint16 port) {
        if (source != m_link)
            return;
        m_listenPort = listening ? port : 0U;
        emit tcpServerStateChanged(listening, m_listenPort);
    });

    /* 链路信号统一携带socket指针，便于按客户端路由。 */
    connect(m_link, &TcpLink::clientConnected, this, &DeviceConnectionService::onClientConnected);
    connect(m_link, &TcpLink::clientDisconnected, this, &DeviceConnectionService::onClientDisconnected);
    connect(source,&TcpLink::clientDataReceived,this,[this,source](QTcpSocket *socket,const QByteArray &data) {
        if(source!=m_link) return;
        onClientDataReceived(socket,data);
        // 每个客户端只允许一个4KiB块在跨线程投递中，避免无界Qt事件队列。
        QMetaObject::invokeMethod(source,[source,socket]{source->acknowledgeReceived(socket);},Qt::QueuedConnection);
    });
    connect(m_link, &TcpLink::errorOccurred, this, &DeviceConnectionService::onLinkError);

    connect(m_thread, &QThread::finished, m_link, &QObject::deleteLater);

    m_thread->start();

    /* 在通信线程中启动监听。 */
    QMetaObject::invokeMethod(m_link, &TcpLink::open, Qt::QueuedConnection);

    return true;
}

/** @brief 停止监听并断开所有客户端（委托给 stopAll()）。 */
void DeviceConnectionService::stop()
{
    stopAll();
}

/** @brief 关闭链路、退出线程、清除所有客户端会话并释放资源。 */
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
    m_receptionPaused=false;
    emit tcpServerStateChanged(false, 0U);
}

/** @brief 向指定 slot 的客户端发送原始数据，写入成功后发射 rawDataSent 信号。 */
bool DeviceConnectionService::sendRawData(int slot, const QByteArray &data)
{
    /* [任务步骤09.1] 确认Qt TCP服务端链路对象仍然有效。 */
    if (m_link == nullptr)
        return false;

    /* [任务步骤09.2] 找到已绑定该slot的嵌入式客户端，只向对应套接字写入。 */
    for (auto it = m_clients.begin(); it != m_clients.end(); ++it) {
        if (it.value().slot == slot) {
            /* [任务步骤09.3] 跨线程写入TcpLink，并在成功后发出发送日志信号。 */
            const bool ok = writeToSocket(it.key(), data);
            if (ok)
                emit rawDataSent(slot, data);
            return ok;
        }
    }
    return false;
}

/** @brief 查询 TcpLink 是否处于监听状态。 */
bool DeviceConnectionService::isListening() const
{
    return m_listenPort != 0U;
}

/** @brief 遍历 m_clients 检查指定 slot 是否有已连接并已识别的客户端。 */
bool DeviceConnectionService::isConnected(int slot) const
{
    for (auto it = m_clients.begin(); it != m_clients.end(); ++it) {
        if (it.value().slot == slot)
            return it.value().connected;
    }
    return false;
}

/** @brief 返回 TcpLink 当前监听端口，链路已销毁时返回缓存的 m_listenPort。 */
quint16 DeviceConnectionService::listenPort() const
{
    return m_listenPort;
}

/** @brief 根据 QTcpSocket 指针查找对应 session 的 slot 号，未找到返回 -1。 */
int DeviceConnectionService::slotOf(QTcpSocket *socket) const
{
    auto it = m_clients.find(socket);
    return it != m_clients.end() ? it.value().slot : -1;
}

/** @brief 线程安全的套接字写入：在通信线程直接写，否则通过 BlockingQueuedConnection 跨线程委托。 */
bool DeviceConnectionService::writeToSocket(QTcpSocket *socket,
                                             const QByteArray &data)
{
    if (m_link == nullptr || socket == nullptr || data.isEmpty())
        return false;

    if (QThread::currentThread() == m_link->thread())
        return m_link->write(socket, data);

    bool written = false;
    TcpLink *const link = m_link;
    const bool invoked = QMetaObject::invokeMethod(
        link,
        [link, socket, data, &written]() {
            written = link->write(socket, data);
        },
        Qt::BlockingQueuedConnection);
    return invoked && written;
}

/** @brief 为新接入的客户端创建未识别 slot 的初始会话并记录日志。 */
void DeviceConnectionService::onClientConnected(QTcpSocket *socket)
{
    if (socket == nullptr)
        return;
    /* 新客户端尚未识别设备号，slot暂置-1，等待心跳帧解析。 */
    ClientSession session;
    session.slot = -1;
    session.connected = false;
    m_clients.insert(socket, session);

    qDebug().noquote() << QStringLiteral("[DevConn] 客户端已连接，等待心跳识别");
}

/** @brief 清理离线客户端会话，已识别设备号的发射 connectionStateChanged(false)。 */
void DeviceConnectionService::onClientDisconnected(QTcpSocket *socket)
{
    if (socket == nullptr)
        return;
    const int slot = slotOf(socket);
    if (slot >= 0) {
        qDebug().noquote()
            << QStringLiteral("[DevConn] 客户端断开 slot=%1 boardId=%2 → 发射 connected=false")
                   .arg(slot).arg(slot + 1);
        emit connectionStateChanged(slot, false);
    } else {
        qDebug() << "[DevConn] 未识别客户端断开（尚未从心跳解析出设备号）";
    }
    m_clients.remove(socket);
}

/** @brief 用独立 codec 处理数据帧：生成心跳应答、识别设备号路由、转发原始业务数据。 */
void DeviceConnectionService::onClientDataReceived(QTcpSocket *socket, const QByteArray &data)
{
    auto it = m_clients.find(socket);
    if (it == m_clients.end())
        return;

    /* 用该客户端独立的codec解析并生成心跳应答。 */
    QByteArray ack = it.value().codec.process(data);
    if (!ack.isEmpty() && m_link != nullptr) {
        (void)writeToSocket(socket, ack);
    }

    /* 心跳帧可能首次携带设备号，识别后路由到对应槽位。 */
    const int parsedSlot = it.value().codec.takeSlot();
    if (parsedSlot >= 0) {
        if (it.value().slot != parsedSlot) {
            it.value().slot = parsedSlot;
            it.value().connected = true;
            qDebug().noquote()
                << QStringLiteral("[DevConn] 首次识别设备号 slot=%1 boardId=%2 → 发射 connected=true")
                       .arg(parsedSlot).arg(parsedSlot + 1);
            emit connectionStateChanged(parsedSlot, true);
        }
    }

    /*
     * Note 1: 非心跳BACP帧不会携带认槽信息，takeSlot()返回-1属于正常情况。
     * 连接一经心跳识别，状态、指标和完成帧继续沿用会话slot原样上传，禁止
     * 把正常业务帧记录为“槽位解析失败”；真实CRC和boardId错误由codec单独报告。
     */
    emit rawDataReceived(it.value().slot, data);
}

/** @brief 将链路层错误转换为携带 slot=-1 的统一 errorOccurred 信号。 */
void DeviceConnectionService::onLinkError(const QString &message)
{
    emit errorOccurred(-1, message);
}

void DeviceConnectionService::setReceptionPaused(bool paused)
{
    if(m_receptionPaused==paused)return;
    m_receptionPaused=paused;
    auto *link=m_link;
    if(link) QMetaObject::invokeMethod(link,[link,paused]{link->setReceptionPaused(paused);},Qt::QueuedConnection);
}
