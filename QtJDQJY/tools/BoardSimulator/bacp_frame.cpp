/**
 * @file bacp_frame.cpp
 * @brief 板卡侧 BACP V1 帧编码与流式拆帧实现。
 */
#include "bacp_frame.h"

namespace bacp {
namespace {
void writeLe16(QByteArray &bytes, qsizetype offset, quint16 value)
{
    bytes[offset] = char(value & 0xFFU);
    bytes[offset + 1] = char((value >> 8U) & 0xFFU);
}
} // namespace

/** @brief CRC-16/MODBUS（初值0xFFFF，多项式0xA001反向），与两端总线实现一致。 */
quint16 crc16(const QByteArray &data)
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

/** @brief CRC-32/ISO-HDLC，用于配置快照与执行计划末尾校验。 */
quint32 crc32(const QByteArray &data)
{
    quint32 crc = 0xFFFFFFFFU;
    for (const char value : data) {
        crc ^= quint8(value);
        for (quint8 bit = 0U; bit < 8U; ++bit)
            crc = (crc & 0x00000001U) != 0U ? (crc >> 1U) ^ 0xEDB88320U : crc >> 1U;
    }
    return crc ^ 0xFFFFFFFFU;
}

QByteArray pack(const Frame &frame)
{
    QByteArray bytes(kHeaderSize + frame.payload.size() + kCrcSize, char(0));
    bytes[0] = char(kMagic);
    bytes[1] = char(kVersion);
    bytes[2] = char(frame.command);
    bytes[5] = char(kGlobalChannel);
    bytes[6] = char(frame.flags);
    bytes[7] = char(frame.sequence);
    for (int index = 0; index < 8; ++index)
        bytes[8 + index] = char(frame.param[index]);
    writeLe16(bytes, 16, quint16(frame.payload.size()));
    bytes.replace(kHeaderSize, frame.payload.size(), frame.payload);
    writeLe16(bytes, bytes.size() - kCrcSize, crc16(bytes.first(bytes.size() - kCrcSize)));
    return bytes;
}

QString commandName(quint8 command)
{
    switch (command) {
    case Heartbeat: return QStringLiteral("HEARTBEAT");
    case HeartbeatAck: return QStringLiteral("HEARTBEAT_ACK");
    case SetTestConfig: return QStringLiteral("SET_TEST_CONFIG");
    case ValidateConfig: return QStringLiteral("VALIDATE_CONFIG");
    case ValidateConfigAck: return QStringLiteral("VALIDATE_CONFIG_ACK");
    case StartTest: return QStringLiteral("START_TEST");
    case StartTestAck: return QStringLiteral("START_TEST_ACK");
    case StopTest: return QStringLiteral("STOP_TEST");
    case StopTestAck: return QStringLiteral("STOP_TEST_ACK");
    case GetTestStatus: return QStringLiteral("GET_TEST_STATUS");
    case PowerApplied: return QStringLiteral("POWER_APPLIED");
    case SetTestPlan: return QStringLiteral("SET_TEST_PLAN");
    case StepSequenceEnd: return QStringLiteral("STEP_SEQUENCE_END");
    case StateChanged: return QStringLiteral("STATE_CHANGED");
    case PowerRequest: return QStringLiteral("POWER_REQUEST");
    case SampleSnapshot: return QStringLiteral("SAMPLE_SNAPSHOT");
    case ContactEvent: return QStringLiteral("CONTACT_EVENT");
    case MetricResult: return QStringLiteral("METRIC_RESULT");
    case FaultEvent: return QStringLiteral("FAULT_EVENT");
    case TestFinished: return QStringLiteral("TEST_FINISHED");
    default: return QStringLiteral("UNKNOWN(0x%1)")
                        .arg(command, 2, 16, QLatin1Char('0')).toUpper();
    }
}

QString unitName(quint8 unit)
{
    switch (unit) {
    case UnitMicrovolt: return QStringLiteral("uV");
    case UnitMicroamp: return QStringLiteral("uA");
    case UnitMilliohm: return QStringLiteral("mOhm");
    case UnitMilliwatt: return QStringLiteral("mW");
    case UnitMicrosecond: return QStringLiteral("us");
    default: return QStringLiteral("unit%1").arg(unit);
    }
}

void FrameAssembler::feed(const QByteArray &data)
{
    m_buffer.append(data);
    for (;;) {
        const qsizetype magicIndex = m_buffer.indexOf(char(kMagic));
        if (magicIndex < 0) {
            m_droppedBytes += quint32(m_buffer.size());
            m_buffer.clear();
            return;
        }
        if (magicIndex > 0) {
            m_droppedBytes += quint32(magicIndex);
            m_buffer.remove(0, magicIndex);
        }
        if (m_buffer.size() < kHeaderSize)
            return;

        const PayloadReader header(m_buffer);
        if (header.u8(1) != kVersion || header.u16(16) > kMaxPayload) {
            ++m_droppedBytes;
            m_buffer.remove(0, 1);
            continue;
        }
        const qsizetype frameLength = kHeaderSize + header.u16(16) + kCrcSize;
        if (m_buffer.size() < frameLength)
            return;

        const QByteArray candidate = m_buffer.first(frameLength);
        const PayloadReader tail(candidate);
        if (crc16(candidate.first(frameLength - kCrcSize)) != tail.u16(frameLength - kCrcSize)) {
            ++m_crcErrors;
            ++m_droppedBytes;
            m_buffer.remove(0, 1);
            continue;
        }
        m_buffer.remove(0, frameLength);

        Frame frame;
        frame.command = tail.u8(2);
        frame.flags = tail.u8(6);
        frame.sequence = tail.u8(7);
        for (int index = 0; index < 8; ++index)
            frame.param[index] = tail.u8(8 + index);
        frame.payload = candidate.sliced(kHeaderSize, frameLength - kHeaderSize - kCrcSize);
        m_frames.append(frame);
    }
}

QList<Frame> FrameAssembler::takeFrames()
{
    QList<Frame> frames;
    frames.swap(m_frames);
    return frames;
}

void FrameAssembler::reset()
{
    m_buffer.clear();
    m_frames.clear();
    m_crcErrors = 0U;
    m_droppedBytes = 0U;
}
} // namespace bacp
