/**
 * @file BacpHeartbeatCodec.h
 * @brief BACP心跳流式编解码器——TCP字节流拆包、CRC校验与自动应答。
 */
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

    /** @brief 构造带 1 基板卡 ID 的空负载心跳请求（param[0]=boardId）。 */
    static QByteArray buildHeartbeatRequest(quint8 sequence, quint8 boardId);

    /**
     * @brief 从心跳帧中解析嵌入式上报的板卡槽位(设备号)。
     * @param frame 已校验完整的BACP心跳帧字节。
     * @param[out] slot 输出 0 基槽位 0..N-1；解析失败或字段缺失时置为 -1。
     * @return 成功解析返回 true。
     *
     * 约定：心跳帧头 param[0] (帧偏移 8 的 param 区首字节) 携带 1 基板卡 ID(1..8)，
     * 解析时转换为 0 基槽位(0..7)。与嵌入式端 bus_protocol 约定一致，属协议双端同步字段。
     */
    static bool parseSlot(const QByteArray &frame, int &slot);

    /**
     * @brief 快速判断原始数据是否可能为BACP心跳帧（不依赖流式缓存）。
     * @param data 任意原始字节。
     * @return 数据长度≥3且头3字节匹配心跳帧特征时返回true。
     *
     * 用于日志窗口过滤：纯心跳帧仅更新LED指示灯，不写日志。
     */
    static bool looksLikeHeartbeat(const QByteArray &data);

    /**
     * @brief 取出最近一次 process() 解析到的板卡槽位，并清除待读取标志。
     * @return 最近解析到的槽位 0..N-1；本帧未携带设备号时返回 -1。
     */
    int takeSlot();

    /**
     * @brief 上一次 process() 处理的所有完整帧是否全都是心跳帧。
     * @return 至少解析出一帧且全为心跳帧时返回 true。
     *
     * 用于日志窗口过滤：只把心跳交给 LED 指示灯，避免高频心跳帧刷屏。
     */
    bool isOnlyHeartbeat() const;

private:
    /** @brief 计算与嵌入式bus_protocol_crc16一致的CRC-16/MODBUS。 */
    static quint16 crc16(const QByteArray &data);
    /** @brief 根据一帧合法心跳请求构造序号和负载一致的应答。 */
    static QByteArray buildHeartbeatAck(const QByteArray &request);

    QByteArray m_receiveBuffer; ///< 保存TCP拆包后尚未接收完整的尾部字节。
    int m_lastSlot = -1;        ///< process()最近一次解析到的板卡槽位。
    bool m_slotPending = false; ///< 是否存在待上层读取的槽位。
    int m_lastFrameCount = 0;   ///< 上次process()抽取的完整帧总数。
    int m_lastHbCount = 0;      ///< 其中属于心跳帧的数量。
};

#endif // BACPHEARTBEATCODEC_H
