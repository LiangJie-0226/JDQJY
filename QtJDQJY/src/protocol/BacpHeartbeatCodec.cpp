/**
 * @file BacpHeartbeatCodec.cpp
 * @brief BACP 心跳帧编解码实现。
 *
 * Author : LiangJie
 * Created: 2026-05-07
 */
#include "BacpHeartbeatCodec.h"

namespace {
constexpr quint8 kMagic = 0xBAU;             ///< BACP同步字。
constexpr quint8 kVersion = 0x01U;           ///< 当前BACP协议版本。
constexpr quint8 kHeartbeat = 0x10U;         ///< 心跳请求命令。
constexpr quint8 kHeartbeatAck = 0x11U;      ///< 心跳应答命令。
constexpr quint8 kGlobalChannel = 0xFFU;     ///< 不属于具体继电器通道的全局通道。
constexpr quint8 kAckRequired = 0x01U;       ///< flags.bit0：请求应答。
constexpr quint8 kIsAck = 0x02U;             ///< flags.bit1：当前帧是应答。
constexpr qsizetype kHeaderSize = 18;        ///< 不含CRC的固定帧头长度。
constexpr qsizetype kCrcSize = 2;            ///< 帧尾CRC长度。
constexpr qsizetype kMaximumPayload = 2048;  ///< 与嵌入式BACP最大负载保持一致。
constexpr int kMaxSlots = 8;                 ///< 单台上位机支持的最大嵌入式设备数量。
}

/** @brief 丢弃当前连接遗留的半帧，避免新客户端继承旧字节。 */
void BacpHeartbeatCodec::reset()
{
    m_receiveBuffer.clear();
}

/** @brief 流式提取BACP帧，并只对合法心跳请求生成应答。 */
QByteArray BacpHeartbeatCodec::process(const QByteArray &data)
{
    QByteArray responses;

    if (data.isEmpty())
        return responses;

    m_receiveBuffer.append(data);

    for (;;) {
        const qsizetype magicIndex = m_receiveBuffer.indexOf(char(kMagic));
        if (magicIndex < 0) {
            m_receiveBuffer.clear();
            break;
        }

        if (magicIndex > 0)
            m_receiveBuffer.remove(0, magicIndex);

        if (m_receiveBuffer.size() < kHeaderSize)
            break;

        if (quint8(m_receiveBuffer.at(1)) != kVersion) {
            m_receiveBuffer.remove(0, 1);
            continue;
        }

        const quint16 payloadLength = quint16(quint8(m_receiveBuffer.at(16)))
                                      | (quint16(quint8(m_receiveBuffer.at(17))) << 8U);
        if (payloadLength > kMaximumPayload) {
            m_receiveBuffer.remove(0, 1);
            continue;
        }

        const qsizetype frameLength = kHeaderSize + payloadLength + kCrcSize;
        if (m_receiveBuffer.size() < frameLength)
            break;

        const QByteArray frame = m_receiveBuffer.first(frameLength);
        m_receiveBuffer.remove(0, frameLength);

        const quint16 receivedCrc = quint16(quint8(frame.at(frameLength - 2)))
                                    | (quint16(quint8(frame.at(frameLength - 1))) << 8U);
        if (crc16(frame.first(frameLength - kCrcSize)) != receivedCrc)
            continue;

        const bool isHeartbeat = quint8(frame.at(2)) == kHeartbeat;
        const bool isGlobal = quint8(frame.at(5)) == kGlobalChannel;
        const bool requestsAck = (quint8(frame.at(6)) & kAckRequired) != 0U;
        if (isHeartbeat && isGlobal && requestsAck) {
            int slot = -1;
            /* 缓存设备号，供上层按slot路由到对应工位卡片。 */
            if (parseSlot(frame, slot)) {
                m_lastSlot = slot;
                m_slotPending = true;
            }
            responses.append(buildHeartbeatAck(frame));
        }
    }

    return responses;
}

/** @brief 取出最近解析到的槽位并清除待读取标志。 */
int BacpHeartbeatCodec::takeSlot()
{
    if (!m_slotPending)
        return -1;
    m_slotPending = false;
    return m_lastSlot;
}

/** @brief 从已校验完整帧的 param[0] 解析板卡槽位。 */
bool BacpHeartbeatCodec::parseSlot(const QByteArray &frame, int &slot)
{
    /* 帧头param区至少需9字节(偏移0..8)才能取到param[0]。 */
    if (frame.size() < kHeaderSize)
        return false;
    /* 约定：嵌入式心跳帧 param[0] 携带 1 基板卡 ID(1..8)，转 0 基槽位(0..7)。 */
    const int boardId = quint8(frame.at(8));
    if (boardId < 1 || boardId > kMaxSlots) {
        slot = -1;
        return false;
    }
    slot = boardId - 1;
    return true;
}

/** @brief 生成固定20字节的空负载心跳请求，供自动测试复用。 */
QByteArray BacpHeartbeatCodec::buildHeartbeatRequest(quint8 sequence)
{
    QByteArray frame(kHeaderSize + kCrcSize, char(0));
    frame[0] = char(kMagic);
    frame[1] = char(kVersion);
    frame[2] = char(kHeartbeat);
    frame[5] = char(kGlobalChannel);
    frame[6] = char(kAckRequired);
    frame[7] = char(sequence);

    const quint16 checksum = crc16(frame.first(kHeaderSize));
    frame[kHeaderSize] = char(checksum & 0xFFU);
    frame[kHeaderSize + 1] = char((checksum >> 8U) & 0xFFU);
    return frame;
}

/** @brief 使用查表等价的逐位算法计算CRC-16/MODBUS。 */
quint16 BacpHeartbeatCodec::crc16(const QByteArray &data)
{
    quint16 crc = 0xFFFFU;
    for (const char value : data) {
        crc ^= quint8(value);
        for (quint8 bit = 0U; bit < 8U; ++bit)
            crc = (crc & 0x0001U) != 0U ? quint16((crc >> 1U) ^ 0xA001U)
                                         : quint16(crc >> 1U);
    }
    return crc;
}

/** @brief 复制请求字段，仅替换命令和flags后重新计算CRC。 */
QByteArray BacpHeartbeatCodec::buildHeartbeatAck(const QByteArray &request)
{
    QByteArray response = request;
    response[2] = char(kHeartbeatAck);
    response[6] = char(kIsAck);

    const qsizetype crcOffset = response.size() - kCrcSize;
    const quint16 checksum = crc16(response.first(crcOffset));
    response[crcOffset] = char(checksum & 0xFFU);
    response[crcOffset + 1] = char((checksum >> 8U) & 0xFFU);
    return response;
}
