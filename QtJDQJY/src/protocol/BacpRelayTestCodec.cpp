#include "BacpRelayTestCodec.h"

namespace {
constexpr quint8 kMagic = 0xBAU;
constexpr quint8 kVersion = 0x01U;
constexpr quint8 kStartTest = 0x22U;
constexpr quint8 kGlobalChannel = 0xFFU;
constexpr quint8 kAckRequired = 0x01U;
constexpr qsizetype kHeaderSize = 18;
constexpr qsizetype kPayloadSize = 8;
constexpr qsizetype kCrcSize = 2;

/** @brief 按BACP小端序写入一个32位无符号整数。 */
void writeLe32(QByteArray &bytes, qsizetype offset, quint32 value)
{
    bytes[offset] = char(value & 0xFFU);
    bytes[offset + 1] = char((value >> 8U) & 0xFFU);
    bytes[offset + 2] = char((value >> 16U) & 0xFFU);
    bytes[offset + 3] = char((value >> 24U) & 0xFFU);
}
}

QByteArray BacpRelayTestCodec::buildStartTest(quint32 taskId,
                                              quint32 configCrc32,
                                              quint8 sequence)
{
    if (taskId == 0U)
        return {};

    QByteArray frame(kHeaderSize + kPayloadSize + kCrcSize, char(0));
    frame[0] = char(kMagic);
    frame[1] = char(kVersion);
    frame[2] = char(kStartTest);
    frame[5] = char(kGlobalChannel);
    frame[6] = char(kAckRequired);
    frame[7] = char(sequence);
    frame[16] = char(kPayloadSize & 0xFF);
    frame[17] = char((kPayloadSize >> 8) & 0xFF);

    writeLe32(frame, kHeaderSize, taskId);
    writeLe32(frame, kHeaderSize + 4, configCrc32);

    const qsizetype crcOffset = kHeaderSize + kPayloadSize;
    const quint16 checksum = crc16(frame.first(crcOffset));
    frame[crcOffset] = char(checksum & 0xFFU);
    frame[crcOffset + 1] = char((checksum >> 8U) & 0xFFU);
    return frame;
}

quint16 BacpRelayTestCodec::crc16(const QByteArray &data)
{
    quint16 crc = 0xFFFFU;
    for (const char value : data) {
        crc ^= quint8(value);
        for (quint8 bit = 0U; bit < 8U; ++bit)
            crc = (crc & 1U) != 0U ? quint16((crc >> 1U) ^ 0xA001U)
                                   : quint16(crc >> 1U);
    }
    return crc;
}
