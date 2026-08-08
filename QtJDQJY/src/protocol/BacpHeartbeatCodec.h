#ifndef BACPHEARTBEATCODEC_H
#define BACPHEARTBEATCODEC_H

#include <QByteArray>

/**
 * @brief BACP心跳流式编解码器。
 *
 * 该类不操作QTcpSocket，也不依赖界面。调用方把TCP收到的任意字节块交给
 * process()，类内部负责处理拆包、粘包、长度、版本和CRC校验，并返回需要
 * 发给嵌入式客户端的心跳应答字节。
 */
class BacpHeartbeatCodec final
{
public:
    /** @brief 清空尚未组成完整BACP帧的缓存。 */
    void reset();

    /**
     * @brief 解析新到达的TCP字节并生成心跳应答。
     * @param data 本次收到的原始字节，可包含半帧、一帧或多帧。
     * @return 所有应答帧连接后的字节串；没有合法心跳请求时返回空数组。
     */
    QByteArray process(const QByteArray &data);

    /** @brief 构造测试或诊断使用的空负载BACP心跳请求。 */
    static QByteArray buildHeartbeatRequest(quint8 sequence);

private:
    /** @brief 计算与嵌入式bus_protocol_crc16一致的CRC-16/MODBUS。 */
    static quint16 crc16(const QByteArray &data);
    /** @brief 根据一帧合法心跳请求构造序号和负载一致的应答。 */
    static QByteArray buildHeartbeatAck(const QByteArray &request);

    QByteArray m_receiveBuffer; ///< 保存TCP拆包后尚未接收完整的尾部字节。
};

#endif // BACPHEARTBEATCODEC_H
