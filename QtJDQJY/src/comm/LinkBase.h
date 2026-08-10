#ifndef LINKBASE_H
#define LINKBASE_H

#include <QObject>
#include <QByteArray>
#include <QString>
/* QTcpSocket前向声明，用于多客户端链路按socket区分。 */
class QTcpSocket;

/**
 * @file LinkBase.h
 * @brief 通信链路抽象基类
 *
 * 定义了所有通信链路（串口、TCP 等）的公共接口，
 * 采用 Qt 信号槽机制实现异步数据接收与状态通知。
 */

/**
 * @brief 通信链路抽象基类
 *
 * 提供打开、关闭、写入等基础操作，并发射连接状态变化、
 * 数据接收、错误发生等信号，供上层统一调用。
 */
class LinkBase : public QObject
{
    Q_OBJECT
public:
    explicit LinkBase(QObject *parent = nullptr) : QObject(parent) {}
    virtual ~LinkBase() = default;

    /**
     * @brief 打开通信链路
     * @return bool 打开成功返回 true
     */
    virtual bool open() = 0;

    /**
     * @brief 关闭通信链路
     */
    virtual void close() = 0;

    /**
     * @brief 判断链路是否已打开
     * @return bool 已打开返回 true
     */
    virtual bool isOpen() const = 0;

    /**
     * @brief 向指定嵌入式客户端写入数据（多客户端链路通用接口）
     * @param socket 目标客户端套接字，单客户端链路可忽略
     * @param data 待发送的字节数据
     * @return bool 写入成功返回 true
     */
    virtual bool write(QTcpSocket *socket, const QByteArray &data) = 0;

signals:
    void errorOccurred(const QString &message); ///< 错误发生信号，携带错误描述
};

#endif // LINKBASE_H
