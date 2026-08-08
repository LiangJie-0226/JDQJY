/**
 * @file tcp_connection_test.cpp
 * @brief 验证Qt TCP服务端与模拟嵌入式客户端的基础连接和双向字节传输。
 */
#include "comm/LinkBase.h"
#include "comm/TcpLink.h"
#include "comm/DeviceConnectionService.h"
#include "protocol/BacpHeartbeatCodec.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QHostAddress>
#include <QTcpSocket>
#include <QTextStream>

#include <functional>

/** @brief 输出失败原因并返回条件值。 */
static bool requireCondition(bool condition, const QString &message)
{
    if (!condition)
        QTextStream(stderr) << "FAIL: " << message << '\n';
    return condition;
}

/** @brief 在保持Qt事件循环运行的同时等待异步网络条件成立。 */
static bool waitUntil(const std::function<bool()> &condition, int timeoutMs)
{
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < timeoutMs)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    return condition();
}

/** @brief 执行监听、连接、双向传输和断线通知完整验证。 */
static bool verifyTcpConnection()
{
    TcpLink server;
    server.setListenPort(26000U);

    bool connected = false;
    bool disconnected = false;
    QByteArray serverReceived;
    QObject::connect(&server, &LinkBase::connected,
                     [&connected]() { connected = true; });
    QObject::connect(&server, &LinkBase::disconnected,
                     [&disconnected]() { disconnected = true; });
    QObject::connect(&server, &LinkBase::dataReceived,
                     [&serverReceived](const QByteArray &data) { serverReceived.append(data); });

    if (!requireCondition(server.open() && server.isListening(),
                          QStringLiteral("Qt TCP服务端无法监听测试端口")))
        return false;

    QTcpSocket embeddedClient;
    embeddedClient.connectToHost(QHostAddress::LocalHost, 26000U);
    if (!requireCondition(waitUntil([&]() {
                              return embeddedClient.state() == QAbstractSocket::ConnectedState
                                     && connected && server.isOpen();
                          }, 1000),
                          QStringLiteral("模拟嵌入式客户端无法连接Qt服务端")))
        return false;

    const QByteArray request("embedded-to-qt");
    embeddedClient.write(request);
    embeddedClient.flush();
    if (!requireCondition(waitUntil([&]() { return serverReceived == request; }, 1000),
                          QStringLiteral("Qt服务端未收到嵌入式客户端字节")))
        return false;

    const QByteArray response("qt-to-embedded");
    if (!requireCondition(server.write(response),
                          QStringLiteral("Qt服务端无法发送测试字节")))
        return false;
    if (!requireCondition(waitUntil([&]() {
                              return embeddedClient.bytesAvailable() >= response.size();
                          }, 1000),
                          QStringLiteral("模拟嵌入式客户端未收到Qt字节")))
        return false;
    if (!requireCondition(embeddedClient.readAll() == response,
                          QStringLiteral("TCP双向传输内容不一致")))
        return false;

    embeddedClient.disconnectFromHost();
    if (!requireCondition(waitUntil([&]() { return disconnected && !server.isOpen(); }, 1000),
                          QStringLiteral("客户端断开后Qt未更新连接状态")))
        return false;

    server.close();
    QTextStream(stdout) << "PASS: Qt TCP server and embedded client connection verification\n";
    return true;
}

/** @brief 验证主程序实际使用的连接服务能够监听、接入、停止并重新监听。 */
static bool verifyConnectionServiceLifecycle()
{
    DeviceConnectionService service;
    bool connected = false;
    QByteArray serviceReceived;
    QObject::connect(&service, &DeviceConnectionService::connectionStateChanged,
                     [&connected](bool value) { connected = value; });
    QObject::connect(&service, &DeviceConnectionService::rawDataReceived,
                     [&serviceReceived](const QByteArray &data) { serviceReceived.append(data); });

    if (!requireCondition(service.startTcpServer(26001U) && service.isListening(),
                          QStringLiteral("DeviceConnectionService无法启动监听")))
        return false;

    QTcpSocket embeddedClient;
    embeddedClient.connectToHost(QHostAddress::LocalHost, 26001U);
    if (!requireCondition(waitUntil([&]() {
                              return embeddedClient.state() == QAbstractSocket::ConnectedState
                                     && connected && service.isConnected();
                          }, 1000),
                          QStringLiteral("模拟嵌入式客户端无法接入连接服务")))
        return false;

    const QByteArray request("binary-rx-test");
    embeddedClient.write(request);
    embeddedClient.flush();
    if (!requireCondition(waitUntil([&]() { return serviceReceived == request; }, 1000),
                          QStringLiteral("连接服务未透传嵌入式原始字节")))
        return false;

    const QByteArray response("binary-tx-test");
    if (!requireCondition(service.sendRawData(response),
                          QStringLiteral("连接服务无法发送原始字节")))
        return false;
    if (!requireCondition(waitUntil([&]() {
                              return embeddedClient.bytesAvailable() >= response.size();
                          }, 1000)
                              && embeddedClient.readAll() == response,
                          QStringLiteral("模拟嵌入式客户端未收到连接服务原始字节")))
        return false;

    /* 模拟嵌入式把一帧BACP心跳拆成两次TCP发送，验证服务端流式解析和自动应答。 */
    const quint8 heartbeatSequence = 0x35U;
    const QByteArray heartbeat = BacpHeartbeatCodec::buildHeartbeatRequest(heartbeatSequence);
    embeddedClient.write(heartbeat.first(7));
    embeddedClient.flush();
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    if (!requireCondition(embeddedClient.bytesAvailable() == 0,
                          QStringLiteral("BACP心跳半帧到达时不应提前应答")))
        return false;

    embeddedClient.write(heartbeat.sliced(7));
    embeddedClient.flush();
    if (!requireCondition(waitUntil([&]() { return embeddedClient.bytesAvailable() >= 20; }, 1000),
                          QStringLiteral("连接服务没有自动回复BACP心跳")))
        return false;

    const QByteArray heartbeatAck = embeddedClient.readAll();
    if (!requireCondition(heartbeatAck.size() == 20
                              && quint8(heartbeatAck.at(0)) == 0xBAU
                              && quint8(heartbeatAck.at(2)) == 0x11U
                              && quint8(heartbeatAck.at(5)) == 0xFFU
                              && quint8(heartbeatAck.at(6)) == 0x02U
                              && quint8(heartbeatAck.at(7)) == heartbeatSequence,
                          QStringLiteral("BACP心跳应答字段不正确")))
        return false;

    service.stop();
    if (!requireCondition(!service.isListening() && !service.isConnected(),
                          QStringLiteral("连接服务停止后状态未清零")))
        return false;

    /* 重新绑定同一端口，用于覆盖旧实现异步close导致端口残留的问题。 */
    if (!requireCondition(service.startTcpServer(26001U) && service.isListening(),
                          QStringLiteral("连接服务停止后无法重新监听同一端口")))
        return false;

    service.stop();
    return true;
}

/** @brief 创建Qt核心事件循环并返回基础连接测试结果。 */
int main(int argc, char *argv[])
{
    QCoreApplication application(argc, argv);
    if (!verifyTcpConnection())
        return 1;
    if (!verifyConnectionServiceLifecycle())
        return 1;
    QTextStream(stdout) << "PASS: DeviceConnectionService listen and reconnect lifecycle verification\n";
    return 0;
}
