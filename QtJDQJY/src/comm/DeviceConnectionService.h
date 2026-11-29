/**
 * @file DeviceConnectionService.h
 * @brief Qt多客户端连接管理服务。
 *
 * 本类基于单一 TCP 服务端（一个监听端口）接收 N 个嵌入式客户端连接，
 * 每个客户端独立维护一路 BacpHeartbeatCodec 会话，按嵌入式心跳帧上报的
 * 设备号(0..N-1) 路由到对应槽位；信号全部携带 slot 以区分不同设备。
 * 内置 BacpHeartbeatCodec 自动应答嵌入式 BACP 心跳，不解析业务协议。
 */
#ifndef DEVICECONNECTIONSERVICE_H
#define DEVICECONNECTIONSERVICE_H

#include <QObject>
#include <QByteArray>
#include <QString>
#include <QMap>
#include "TcpLink.h"
#include "protocol/BacpHeartbeatCodec.h"

/**
 * @brief Qt多客户端连接管理服务。
 *
 * @section threading 线程模型
 * - **通信线程**：m_link（TcpLink）运行于独立的 m_thread，负责 TCP 监听与套接字 I/O。
 * - **主线程**：本对象的公共 API（sendRawData/isConnected 等）和所有私槽
 *   （onClientConnected 等）均在主线程执行；跨线程信号通过 Qt::AutoConnection
 *   自动排队。
 * - **m_clients 线程安全**：仅主线程访问（私槽 + 公共查询接口），无需额外加锁。
 * - 公共 API 均由本对象所属线程调用；writeToSocket 委托通信线程写入。
 */
class DeviceConnectionService final : public QObject
{
    Q_OBJECT
public:
    /** @brief 单台上位机支持的最大嵌入式设备数量。 */
    static constexpr int kMaxSlots = 8;

    /** @brief 创建尚未启动监听的连接服务。 */
    explicit DeviceConnectionService(QObject *parent = nullptr);
    /** @brief 析构前停止全部监听并回收通信线程。 */
    ~DeviceConnectionService() override;

    /**
     * @brief 在指定端口启动单一 TCP 服务端，可接收多个嵌入式客户端。
     * @param port 监听端口，默认 6000。
     * @return 已提交启动请求返回true，实际结果由tcpServerStateChanged或errorOccurred报告。
     */
    bool startTcpServer(quint16 port = 6000U);
    /** @brief 停止监听并断开所有嵌入式客户端。 */
    void stop();
    /**
     * @brief 向指定 slot 的已连接嵌入式客户端发送原始二进制数据。
     * @param slot 设备槽位（0..N-1，由嵌入式心跳帧上报的设备号决定）。
     * @param data 待发送字节。
     * @note 在本对象所属线程调用，内部跨线程等待套接字缓冲区接收结果。
     */
    bool sendRawData(int slot, const QByteArray &data);
    /** @brief 返回服务端是否正在监听。 */
    bool isListening() const;
    /** @brief 返回指定 slot 的嵌入式客户端是否已连接。 */
    bool isConnected(int slot) const;
    /** @brief 返回实际监听端口，未监听时返回0。 */
    quint16 listenPort() const;
    /** @brief 写入高水位背压；只暂停接收，不影响STOP等命令发送。 */
    void setReceptionPaused(bool paused);

signals:
    /** @brief TCP 服务端监听状态发生变化。 */
    void tcpServerStateChanged(bool listening, quint16 port);
    /** @brief 第 slot 路嵌入式客户端连接状态发生变化（含首次心跳识别设备号）。 */
    void connectionStateChanged(int slot, bool connected);
    /** @brief 监听器或客户端套接字发生错误（携带 slot 以便区分设备，未定位时 slot 为 -1）。 */
    void errorOccurred(int slot, const QString &message);
    /** @brief 收到第 slot 路嵌入式客户端发来的原始二进制数据，不做协议解析。 */
    void rawDataReceived(int slot, const QByteArray &data);
    /** @brief 第 slot 路原始二进制数据已成功写入 Qt 套接字发送缓冲区。 */
    void rawDataSent(int slot, const QByteArray &data);

private slots:
    /** @brief 新的嵌入式客户端已接入，初始化独立 codec 会话。 */
    void onClientConnected(QTcpSocket *socket);
    /** @brief 嵌入式客户端已离线，清理其会话并广播断线。 */
    void onClientDisconnected(QTcpSocket *socket);
    /** @brief 嵌入式客户端到达原始字节：转发、按设备号路由、自动回复心跳。 */
    void onClientDataReceived(QTcpSocket *socket, const QByteArray &data);
    /** @brief 把链路错误转换为带 slot 的统一错误信号（未定位 slot 时取 -1）。 */
    void onLinkError(const QString &message);

private:
    /** @brief 单路嵌入式会话的全部运行上下文。 */
    struct ClientSession {
        int slot = -1;                  ///< 已识别的槽位；-1 表示尚未从心跳帧解析出设备号。
        BacpHeartbeatCodec codec;       ///< 不接触 UI 和 socket 的 BACP 心跳解析器。
        bool connected = false;         ///< 当前是否已连接并识别设备号。
    };

    /** @brief 根据 socket 找到已连接槽位，未识别时返回 -1。 */
    int slotOf(QTcpSocket *socket) const;
    /**
     * @brief 在 TcpLink 所属通信线程中写入数据。
     *
     * 已在通信线程 → 直接调用 m_link->write()。
     * 在其他线程   → 通过 BlockingQueuedConnection 将 lambda 投递到通信线程同步等待结果。
     *
     * @note QTcpSocket 非线程安全，禁止跨线程直写；本函数封装了线程调度逻辑。
     */
    bool writeToSocket(QTcpSocket *socket, const QByteArray &data);
    /** @brief 停止监听并回收所有客户端会话。 */
    void stopAll();

    TcpLink *m_link = nullptr;          ///< 多客户端 TCP 服务端链路，运行在独立线程。
    QThread *m_thread = nullptr;        ///< TCP 监听和套接字事件线程。
    /** @brief 按 socket 索引的多路客户端会话；仅主线程访问，无需锁。 */
    QMap<QTcpSocket *, ClientSession> m_clients;
    bool m_receptionPaused = false;
    quint16 m_listenPort = 0U;         ///< 当前实际监听端口。
};

#endif // DEVICECONNECTIONSERVICE_H
