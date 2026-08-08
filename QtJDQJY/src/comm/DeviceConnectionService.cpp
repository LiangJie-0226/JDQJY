/**
 * @file DeviceConnectionService.cpp
 * @brief DeviceConnectionService 实现：TCP 服务端生命周期管理、跨线程收发与 BACP 心跳自动应答。
 */

/* 引入连接管理服务声明。 */
#include "DeviceConnectionService.h"
/* 引入统一链路接口，用于信号连接和安全关闭。 */
#include "LinkBase.h"
/* 引入Qt TCP服务端链路实现。 */
#include "TcpLink.h"
/* QMetaObject用于把监听和关闭操作投递到通信线程。 */
#include <QMetaObject>
/* QThread承载QTcpServer和QTcpSocket事件循环。 */
#include <QThread>

/** @brief 创建空闲连接服务。 */
DeviceConnectionService::DeviceConnectionService(QObject *parent)
    : QObject(parent)
{
}

/** @brief 析构时统一停止底层链路。 */
DeviceConnectionService::~DeviceConnectionService()
{
    stop();
}

/** @brief 创建通信线程并启动TCP服务端。 */
bool DeviceConnectionService::startTcpServer(quint16 port)
{
    /* 端口0不属于有效业务配置。 */
    if (port == 0U) {
        emit errorOccurred(QStringLiteral("TCP监听端口不能为0"));
        return false;
    }

    /*
     * 已经监听同一端口时直接返回成功。
     */
    if (m_listening && m_link != nullptr && m_listenPort == port)
        return true;

    /* 监听端口发生变化或旧链路异常时，完整释放旧监听器和旧客户端。 */
    stop();

    /* 创建只负责服务端监听和原始字节传输的链路。 */
    TcpLink *tcpLink = new TcpLink();
    tcpLink->setListenPort(port);
    m_link = tcpLink;

    /* 创建独立事件线程，避免网络操作阻塞界面。 */
    m_thread = new QThread(this);
    m_link->moveToThread(m_thread);
    /* 线程退出时在正确的线程上下文中回收链路对象。 */
    connect(m_thread, &QThread::finished,
            m_link, &QObject::deleteLater);

    /* 连接、断开和错误信号排队返回连接服务所属线程。 */
    connect(m_link, &LinkBase::connected,
            this, &DeviceConnectionService::onConnected, Qt::QueuedConnection);
    connect(m_link, &LinkBase::disconnected,
            this, &DeviceConnectionService::onDisconnected, Qt::QueuedConnection);
    connect(m_link, &LinkBase::errorOccurred,
            this, &DeviceConnectionService::errorOccurred, Qt::QueuedConnection);
    /* 原始字节只透传给调试窗口或后续协议层，本服务不解释数据内容。 */
    connect(m_link, &LinkBase::dataReceived,
            this, &DeviceConnectionService::onRawDataReceived, Qt::QueuedConnection);

    /* 当前阶段没有上层协议对象，直接启动TCP监听线程。 */
    m_thread->start();

    /* open只绑定监听端口，不等待嵌入式接入，因此不会长时间阻塞。 */
    bool opened = false;
    QMetaObject::invokeMethod(m_link,
                              [this, &opened]() { opened = m_link->open(); },
                              Qt::BlockingQueuedConnection);

    /* 保存并公布监听结果。 */
    m_listening = opened;
    m_listenPort = opened ? port : 0U;
    emit tcpServerStateChanged(m_listening, m_listenPort);

    /* 端口绑定失败时立即回收无效链路。 */
    if (!opened)
        stop();
    return opened;
}

/** @brief 在线程安全的前提下向嵌入式客户端发送原始二进制数据。 */
bool DeviceConnectionService::sendRawData(const QByteArray &data)
{
    /* 空数据、未连接或通信线程未运行时不执行写操作。 */
    if (data.isEmpty() || !m_connected || m_link == nullptr
        || m_thread == nullptr || !m_thread->isRunning()) {
        return false;
    }

    /* LinkBase属于通信线程，使用阻塞排队调用避免跨线程直接操作QTcpSocket。 */
    bool written = false;
    QMetaObject::invokeMethod(m_link,
                              [this, data, &written]() { written = m_link->write(data); },
                              Qt::BlockingQueuedConnection);
    if (written)
        emit rawDataSent(data);
    return written;
}

/** @brief 停止监听并安全回收通信线程。 */
void DeviceConnectionService::stop()
{
    /*
     * 必须先在通信线程中同步关闭socket，再停止线程。
     * 若这里只投递异步close后立即quit，线程可能先退出事件循环，导致close没有执行，
     * 端口仍被旧QTcpServer占用，下一次启动就会报告“地址已被使用”。
     */
    if (m_link != nullptr) {
        if (m_thread != nullptr && m_thread->isRunning()) {
            QMetaObject::invokeMethod(m_link,
                                      &LinkBase::close,
                                      Qt::BlockingQueuedConnection);
        } else {
            m_link->close();
        }
        m_link = nullptr;
    }

    /* 停止并回收通信线程包装对象。 */
    if (m_thread != nullptr) {
        m_thread->quit();
        m_thread->wait(3000);
        m_thread->deleteLater();
        m_thread = nullptr;
    }

    /* 只在状态真正变化时通知上层，避免重复刷新界面。 */
    if (m_connected) {
        m_connected = false;
        emit connectionStateChanged(false);
    }
    if (m_listening) {
        m_listening = false;
        m_listenPort = 0U;
        emit tcpServerStateChanged(false, 0U);
    }
}

/** @brief 记录嵌入式客户端连接成功。 */
void DeviceConnectionService::onConnected()
{
    if (!m_connected) {
        m_heartbeatCodec.reset();
        m_connected = true;
        emit connectionStateChanged(true);
    }
}

/** @brief 记录嵌入式客户端断开。 */
void DeviceConnectionService::onDisconnected()
{
    if (m_connected) {
        m_heartbeatCodec.reset();
        m_connected = false;
        emit connectionStateChanged(false);
    }
}

/** @brief 保留调试窗口原始数据，同时自动回复嵌入式BACP心跳。 */
void DeviceConnectionService::onRawDataReceived(const QByteArray &data)
{
    emit rawDataReceived(data);

    const QByteArray heartbeatResponses = m_heartbeatCodec.process(data);
    if (!heartbeatResponses.isEmpty() && !sendRawData(heartbeatResponses))
        emit errorOccurred(QStringLiteral("BACP心跳应答发送失败"));
}
