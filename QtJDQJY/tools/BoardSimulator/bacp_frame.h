/**
 * @file bacp_frame.h
 * @brief 板卡侧 BACP V1 帧编码、流式拆帧与命令字定义。
 *
 * 有意不复用上位机的 Codec：模拟器对照 EsJDQJY/app 的 bus_protocol 独立实现，
 * 这样才能作为对照件暴露上位机拆帧或字段布局的问题。
 *
 * 帧结构（多字节字段均为小端）：
 *   0      magic       0xBA
 *   1      version     0x01
 *   2      command     命令字；应答为 命令字|0x80
 *   3      protocol    协议类型（继电器试验为0）
 *   4      workMode    工作模式（0）
 *   5      channel     通道，0xFF表示全局
 *   6      flags       bit0要求应答，bit1本帧是应答，bit2本帧为错误
 *   7      sequence    序号
 *   8..15  param[8]    快速参数
 *   16..17 payloadLen  负载长度
 *   18..N  payload     负载
 *   N+1..N+2 crc16     CRC-16/MODBUS，覆盖帧头与负载
 */
#ifndef BACP_FRAME_H
#define BACP_FRAME_H

#include <QByteArray>
#include <QList>
#include <QString>

namespace bacp {
constexpr quint8 kMagic = 0xBAU;             ///< 帧同步字。
constexpr quint8 kVersion = 0x01U;           ///< 当前协议版本。
constexpr quint8 kGlobalChannel = 0xFFU;     ///< 全局通道。
constexpr qsizetype kHeaderSize = 18;        ///< 帧头长度。
constexpr qsizetype kCrcSize = 2;            ///< 帧尾CRC长度。
constexpr qsizetype kMaxPayload = 2048;      ///< 与两端接收上限一致。

/** @brief 帧头flags位。 */
enum Flag : quint8 {
    AckRequired = 0x01U,  ///< 要求对端应答。
    IsAck = 0x02U,        ///< 本帧是应答。
    IsError = 0x04U       ///< 本帧表示错误。
};

/** @brief 命令字；应答命令为对应请求命令字的 bit7 置1。 */
enum Command : quint8 {
    Heartbeat = 0x10U,
    HeartbeatAck = 0x11U,
    SetTestConfig = 0x20U,
    ValidateConfig = 0x21U,
    StartTest = 0x22U,
    StopTest = 0x23U,
    GetTestStatus = 0x24U,
    PowerApplied = 0x25U,
    SetTestPlan = 0x26U,
    StepSequenceEnd = 0x27U,
    StateChanged = 0x30U,
    PowerRequest = 0x31U,
    SampleSnapshot = 0x32U,
    ContactEvent = 0x33U,
    MetricResult = 0x34U,
    FaultEvent = 0x35U,
    TestFinished = 0x36U,
    ValidateConfigAck = 0xA1U,
    StartTestAck = 0xA2U,
    StopTestAck = 0xA3U
};

/** @brief SET_TEST_PLAN 标准动作码，与固件 bus_relay_plan_action_t 一致。 */
enum PlanAction : quint8 {
    ActionSafeCheck = 1U,
    ActionSetPower = 2U,
    ActionArmAcquisition = 3U,
    ActionSetK0 = 4U,
    ActionSetNmos = 5U,
    ActionMeasureMetrics = 6U,
    ActionLoopStepVoltage = 7U,
    ActionCapturePickupVoltage = 8U,
    ActionCaptureReleaseVoltage = 9U,
    ActionCalculateHoldVoltage = 10U,
    ActionMeasurePickup = 11U,
    ActionMeasureRelease = 12U,
    ActionSafeFinish = 13U
};

/** @brief 指标线路单位，与固件 APP_RELAY_UNIT_* 一致。 */
enum Unit : quint8 {
    UnitMicrovolt = 1U,      ///< 微伏。
    UnitMicroamp = 2U,       ///< 微安。
    UnitMilliohm = 3U,       ///< 毫欧。
    UnitMilliwatt = 4U,      ///< 毫瓦。
    UnitMicrosecond = 5U     ///< 微秒。
};

constexpr quint8 kChannelGlobal = 0xFFU;     ///< 指标通道：全局单值。
constexpr quint8 kChannelRangeLow = 0xFEU;   ///< 保持电压区间低值（释放电压）。
constexpr quint8 kChannelRangeHigh = 0xFDU;  ///< 保持电压区间高值（吸合电压）。

/** @brief 一帧已拆包的BACP报文；负载不含帧尾CRC。 */
struct Frame {
    quint8 command = 0U;      ///< 命令字。
    quint8 flags = 0U;        ///< 标志位。
    quint8 sequence = 0U;     ///< 序号。
    quint8 param[8] = {};     ///< 快速参数。
    QByteArray payload;       ///< 负载。
};

/** @brief 按小端序向负载末尾追加字段。 */
class PayloadWriter {
public:
    PayloadWriter &u8(quint8 value)
    {
        m_data.append(char(value));
        return *this;
    }

    PayloadWriter &u16(quint16 value)
    {
        return u8(quint8(value & 0xFFU)).u8(quint8((value >> 8U) & 0xFFU));
    }

    PayloadWriter &u32(quint32 value)
    {
        for (int shift = 0; shift < 32; shift += 8)
            u8(quint8((value >> quint32(shift)) & 0xFFU));
        return *this;
    }

    PayloadWriter &i32(qint32 value) { return u32(quint32(value)); }

    QByteArray toByteArray() const { return m_data; }

private:
    QByteArray m_data;
};

/** @brief 按偏移读取小端字段；越界读取返回0。 */
class PayloadReader {
public:
    explicit PayloadReader(const QByteArray &data) : m_data(data) {}

    quint8 u8(qsizetype offset) const
    {
        return offset >= 0 && offset < m_data.size() ? quint8(m_data.at(offset)) : 0U;
    }

    quint16 u16(qsizetype offset) const
    {
        return quint16(u8(offset)) | (quint16(u8(offset + 1)) << 8U);
    }

    quint32 u32(qsizetype offset) const
    {
        return quint32(u16(offset)) | (quint32(u16(offset + 2)) << 16U);
    }

    qint32 i32(qsizetype offset) const { return qint32(u32(offset)); }

    qsizetype size() const { return m_data.size(); }

private:
    const QByteArray &m_data;
};

quint16 crc16(const QByteArray &data);
quint32 crc32(const QByteArray &data);
QByteArray pack(const Frame &frame);
QString commandName(quint8 command);
QString unitName(quint8 unit);

/**
 * @class FrameAssembler
 * @brief 把任意TCP字节流切成完整且CRC正确的BACP帧。
 *
 * CRC失败时只丢弃同步字后重新扫描，避免长度字段损坏时把后续合法帧一并吞掉。
 */
class FrameAssembler {
public:
    /** @brief 追加新到的字节。 */
    void feed(const QByteArray &data);

    /** @brief 取走目前已组成的完整帧。 */
    QList<Frame> takeFrames();

    /** @brief 清空缓存与统计。 */
    void reset();

    quint32 crcErrors() const { return m_crcErrors; }
    quint32 droppedBytes() const { return m_droppedBytes; }

private:
    QByteArray m_buffer;
    QList<Frame> m_frames;
    quint32 m_crcErrors = 0U;
    quint32 m_droppedBytes = 0U;
};
} // namespace bacp

#endif // BACP_FRAME_H
