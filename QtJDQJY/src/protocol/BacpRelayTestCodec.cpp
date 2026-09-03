/**
 * @file BacpRelayTestCodec.cpp
 * @brief BACP三模式继电器测试业务帧编解码实现。
 *
 * Author : LiangJie
 * Created: 2026-08-08
 */
#include "BacpRelayTestCodec.h"

#include <QtGlobal>

namespace {
constexpr quint8 kMagic = 0xBAU;             ///< BACP帧同步字（与嵌入式 bus_protocol 一致）。
constexpr quint8 kVersion = 0x01U;           ///< 当前BACP协议版本。
constexpr quint8 kStartTest = 0x22U;         ///< 三模式共用的开始任务命令字（双端同步）。
constexpr quint8 kStartTestAck = 0xA2U;      ///< START_TEST按cmd|0x80规则得到的即时应答。
constexpr quint8 kSetTestConfig = 0x20U;     ///< 下发不可变测试配置快照。
constexpr quint8 kValidateConfig = 0x21U;    ///< 请求校验配置。
constexpr quint8 kValidateConfigAck = 0xA1U; ///< 综合校验应答。
constexpr quint8 kStopTest = 0x23U;          ///< 请求停止试验。
constexpr quint8 kGetTestStatus = 0x24U;     ///< 查询试验状态。
constexpr quint8 kPowerApplied = 0x25U;      ///< Qt 回送电源到位结果。
constexpr quint8 kSetTestPlan = 0x26U;       ///< 下发编译后的执行计划。
constexpr quint8 kStepSequenceEnd = 0x27U;   ///< Qt 通知步进扫描序列结束。
constexpr quint8 kStateChanged = 0x30U;      ///< MCU 上报状态事件。
constexpr quint8 kPowerRequest = 0x31U;      ///< MCU 请求设置电源。
constexpr quint8 kSampleSnapshot = 0x32U;    ///< MCU 上报降采样曲线。
constexpr quint8 kContactEvent = 0x33U;      ///< MCU 上报触点边沿。
constexpr quint8 kFaultEvent = 0x35U;        ///< MCU 上报保护/流程故障。
constexpr quint8 kTestFinished = 0x36U;      ///< MCU 上报最终结论。
constexpr quint8 kMetricResult = 0x34U;      ///< MCU异步上报单项指标。
constexpr quint8 kGlobalChannel = 0xFFU;     ///< 全局通道（不绑定具体继电器通道）。
constexpr quint8 kAckRequired = 0x01U;       ///< flags.bit0：要求嵌入式回传应答。
constexpr qsizetype kHeaderSize = 18;        ///< 不含CRC的BACP帧头长度（magic+ver+cmd+...+payloadLen）。
constexpr qsizetype kPayloadSize = 8;        ///< 开始任务载荷长度（taskId 4B + configCrc32 4B）。
constexpr qsizetype kCrcSize = 2;            ///< 帧尾CRC-16/MODBUS校验长度。
constexpr qsizetype kMaximumPayload = 2048;  ///< 与嵌入式BACP接收上限保持一致。
constexpr qsizetype kConfigHeaderSize = 64;  ///< SET_TEST_CONFIG固定头长度。
constexpr qsizetype kMetricRuleSize = 16;    ///< 单条指标规则长度。
constexpr qsizetype kMetricResultSize = 24;  ///< METRIC_RESULT负载长度。
constexpr qsizetype kStateChangedSize = 16;  ///< STATE_CHANGED负载长度。
constexpr qsizetype kTestFinishedSize = 16;  ///< TEST_FINISHED负载长度。
constexpr qsizetype kPowerRequestSize = 16;  ///< POWER_REQUEST负载长度。
constexpr qsizetype kFaultEventSize = 16;    ///< FAULT_EVENT负载长度。
constexpr qsizetype kPowerAppliedSize = 20;  ///< POWER_APPLIED负载长度。
constexpr qsizetype kStepSeqEndSize = 12;    ///< STEP_SEQUENCE_END负载长度。
constexpr qsizetype kValidateSize = 8;       ///< VALIDATE_CONFIG负载长度。
constexpr qsizetype kValidateAckSize = 16;   ///< VALIDATE_CONFIG_ACK负载长度。
constexpr qsizetype kStopSize = 8;           ///< STOP_TEST负载长度。
constexpr qsizetype kStatusSize = 4;         ///< GET_TEST_STATUS负载长度。

/** @brief 按BACP小端序写入16位无符号整数。 */
void writeLe16(QByteArray &bytes, qsizetype offset, quint16 value)
{
    bytes[offset] = char(value & 0xFFU);
    bytes[offset + 1] = char((value >> 8U) & 0xFFU);
}

/** @brief 按BACP小端序（LSB first）在指定偏移写入一个32位无符号整数。 */
void writeLe32(QByteArray &bytes, qsizetype offset, quint32 value)
{
    bytes[offset] = char(value & 0xFFU);
    bytes[offset + 1] = char((value >> 8U) & 0xFFU);
    bytes[offset + 2] = char((value >> 16U) & 0xFFU);
    bytes[offset + 3] = char((value >> 24U) & 0xFFU);
}

/** @brief 从已验证长度的字节串中读取一个小端32位无符号整数。 */
quint32 readLe32(const QByteArray &bytes, qsizetype offset)
{
    return quint32(quint8(bytes.at(offset)))
        | (quint32(quint8(bytes.at(offset + 1))) << 8U)
        | (quint32(quint8(bytes.at(offset + 2))) << 16U)
        | (quint32(quint8(bytes.at(offset + 3))) << 24U);
}

/** @brief 从已验证长度的字节串读取小端16位无符号整数。 */
quint16 readLe16(const QByteArray &bytes, qsizetype offset)
{
    return quint16(quint8(bytes.at(offset)))
        | (quint16(quint8(bytes.at(offset + 1))) << 8U);
}

/** @brief 本地 CRC-16/MODBUS 计算，供通用命令帧构造使用。 */
quint16 crc16Modbus(const QByteArray &data)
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

/** @brief 构造通用 BACP 命令帧。 */
QByteArray buildCommandFrame(quint8 command,
                             const QByteArray &payload,
                             quint8 sequence,
                             quint8 param0 = 0U)
{
    QByteArray frame(kHeaderSize + payload.size() + kCrcSize, char(0));
    frame[0] = char(kMagic);
    frame[1] = char(kVersion);
    frame[2] = char(command);
    frame[5] = char(kGlobalChannel);
    /* 所有控制命令均要求下位机返回明确应答，超时由命令服务处理。 */
    frame[6] = char(kAckRequired);
    frame[7] = char(sequence);
    frame[8] = char(param0);
    writeLe16(frame, 16, quint16(payload.size()));
    frame.replace(kHeaderSize, payload.size(), payload);
    const quint16 checksum = crc16Modbus(frame.first(frame.size() - kCrcSize));
    writeLe16(frame, frame.size() - kCrcSize, checksum);
    return frame;
}
}

QByteArray BacpRelayTestCodec::buildTestConfig(const TestConfig &config,
                                               quint8 sequence,
                                               quint32 *configCrc32)
{
    if (config.taskId == 0U || config.testMode < 1U || config.testMode > 3U
        || config.contactGroups == 0U || config.metrics.size() > 16) {
        return {};
    }
    const qsizetype payloadSize = kConfigHeaderSize
        + config.metrics.size() * kMetricRuleSize + 4;
    QByteArray payload(payloadSize, char(0));
    writeLe32(payload, 0, config.taskId);
    writeLe16(payload, 4, 1U);
    payload[6] = char(config.testMode);
    payload[7] = char(config.contactGroups);
    writeLe32(payload, 8, config.templateId);
    writeLe32(payload, 12, config.testCaseId);
    writeLe16(payload, 16, config.enabledMetricMask);
    writeLe16(payload, 18, config.requiredMetricMask);
    writeLe32(payload, 20, quint32(config.startVoltageMv));
    writeLe32(payload, 24, quint32(config.maxVoltageMv));
    writeLe32(payload, 28, quint32(config.stepVoltageMv));
    writeLe32(payload, 32, quint32(config.ratedVoltageMv));
    writeLe32(payload, 36, quint32(config.currentLimitUa));
    writeLe32(payload, 40, config.stableTimeMs);
    writeLe32(payload, 44, config.cycleDelayMs);
    writeLe32(payload, 48, config.energizeTimeMs);
    writeLe32(payload, 52, config.deenergizeTimeMs);
    writeLe32(payload, 56, config.actionTimeoutMs);
    writeLe16(payload, 60, config.cycleCount);
    payload[62] = char(config.metrics.size());

    for (qsizetype index = 0; index < config.metrics.size(); ++index) {
        const MetricRule &rule = config.metrics.at(index);
        const qsizetype offset = kConfigHeaderSize + index * kMetricRuleSize;
        payload[offset] = char(rule.itemBit);
        payload[offset + 1] = char(rule.channel);
        payload[offset + 2] = char(rule.flags);
        payload[offset + 3] = char(rule.unit);
        writeLe32(payload, offset + 4, quint32(rule.minimum));
        writeLe32(payload, offset + 8, quint32(rule.maximum));
        writeLe32(payload, offset + 12, rule.linkId);
    }
    const quint32 snapshotCrc = crc32(payload.first(payload.size() - 4));
    writeLe32(payload, payload.size() - 4, snapshotCrc);
    if (configCrc32 != nullptr)
        *configCrc32 = snapshotCrc;

    QByteArray frame(kHeaderSize + payload.size() + kCrcSize, char(0));
    frame[0] = char(kMagic);
    frame[1] = char(kVersion);
    frame[2] = char(kSetTestConfig);
    frame[5] = char(kGlobalChannel);
    frame[7] = char(sequence);
    frame[8] = char(config.testMode);
    writeLe16(frame, 16, quint16(payload.size()));
    frame.replace(kHeaderSize, payload.size(), payload);
    const quint16 checksum = crc16(frame.first(frame.size() - kCrcSize));
    writeLe16(frame, frame.size() - kCrcSize, checksum);
    return frame;
}

/**
 * @brief 构造三模式共用START_TEST帧，编码为28字节整帧（18+8+2）。
 * @param taskId      上位机分配的任务流水号（>0，0值视为无效返回空）。
 * @param testMode    1步进、2额定综合、3老化。
 * @param configCrc32 当前测试配置的CRC32快照（当前未使用，填0）。
 * @param sequence    帧序号（调用方自增，用于应答匹配）。
 * @return 完整的BACP帧；taskId == 0 时返回空 QByteArray。
 *
 * 帧布局（小端序）：
 * | 偏移 | 长度 | 字段         | 本帧取值 | 说明                     |
 * |------|------|-------------|---------|-------------------------|
 * | 0    | 1    | magic       | 0xBA    | BACP同步字              |
 * | 1    | 1    | version     | 0x01    | 协议版本                 |
 * | 2    | 1    | command     | 0x22    | 开始继电器试验            |
 * | 3..4 | 2    | slaveId     | 0x0000  | 保留                    |
 * | 5    | 1    | channel     | 0xFF    | 全局通道                 |
 * | 6    | 1    | flags       | 0x01    | 要求应答                 |
 * | 7    | 1    | sequence    | seq     | 帧序号                   |
 * | 8    | 1    | params[0]   | 1..3    | 测试模式                |
 * | 9..15| 7    | params[1..7]| 0       | 保留                    |
 * | 16..17| 2   | payloadLen  | 8       | 小端序载荷长度            |
 * | 18..21| 4   | taskId      | LE32    | payload 首字段           |
 * | 22..25| 4   | configCrc32 | LE32    | payload 尾字段           |
 * | 26..27| 2   | crc16       |         | 对偏移0..25的CRC-16校验   |
 */
QByteArray BacpRelayTestCodec::buildStartTest(quint32 taskId,
                                              quint8 testMode,
                                              quint32 configCrc32,
                                              quint8 sequence)
{
    /* [任务步骤08.1] 拒绝无效任务号和协议未定义的测试模式。 */
    if (taskId == 0U || testMode < 1U || testMode > 3U)
        return {};

    /* [任务步骤08.2] 按固定帧头、8字节载荷和2字节CRC分配完整报文。 */
    QByteArray frame(kHeaderSize + kPayloadSize + kCrcSize, char(0));
    /* [任务步骤08.3] 填充帧头和载荷，所有多字节字段均采用小端序。 */
    frame[0] = char(kMagic);                          // offset[0]: 同步字
    frame[1] = char(kVersion);                        // offset[1]: 协议版本
    frame[2] = char(kStartTest);                      // offset[2]: 命令=开始试验
    frame[5] = char(kGlobalChannel);                  // offset[5]: 全局通道
    frame[6] = char(kAckRequired);                    // offset[6]: flags=请求应答
    frame[7] = char(sequence);                        // offset[7]: 帧序号
    frame[8] = char(testMode);                        // offset[8]: param[0]测试模式1/2/3
    frame[16] = char(kPayloadSize & 0xFF);            // offset[16]: payloadLen低字节
    frame[17] = char((kPayloadSize >> 8) & 0xFF);     // offset[17]: payloadLen高字节

    // 载荷填充（偏移 18..25 = kHeaderSize .. kHeaderSize + kPayloadSize - 1）
    writeLe32(frame, kHeaderSize, taskId);            // payload[0..3]: 任务号
    writeLe32(frame, kHeaderSize + 4, configCrc32);   // payload[4..7]: 配置CRC32

    /* [任务步骤08.4] 计算CRC-16/MODBUS并写入帧尾，完成BACP报文。 */
    const qsizetype crcOffset = kHeaderSize + kPayloadSize;
    const quint16 checksum = crc16(frame.first(crcOffset));
    frame[crcOffset] = char(checksum & 0xFFU);
    frame[crcOffset + 1] = char((checksum >> 8U) & 0xFFU);
    return frame;
}

QByteArray BacpRelayTestCodec::buildPowerApplied(quint32 taskId,
                                                 quint32 requestId,
                                                 qint32 targetVoltageMv,
                                                 qint32 actualVoltageMv,
                                                 quint8 applied,
                                                 quint8 sequence)
{
    QByteArray payload(kPowerAppliedSize, char(0));
    writeLe32(payload, 0, taskId);
    writeLe32(payload, 4, requestId);
    writeLe32(payload, 8, quint32(targetVoltageMv));
    writeLe32(payload, 12, quint32(actualVoltageMv));
    payload[16] = char(applied);

    QByteArray frame(kHeaderSize + payload.size() + kCrcSize, char(0));
    frame[0] = char(kMagic);
    frame[1] = char(kVersion);
    frame[2] = char(kPowerApplied);
    frame[5] = char(kGlobalChannel);
    frame[7] = char(sequence);
    writeLe16(frame, 16, quint16(payload.size()));
    frame.replace(kHeaderSize, payload.size(), payload);
    const quint16 checksum = crc16(frame.first(frame.size() - kCrcSize));
    writeLe16(frame, frame.size() - kCrcSize, checksum);
    return frame;
}

QByteArray BacpRelayTestCodec::buildValidateConfig(quint32 taskId,
                                                   quint32 configCrc32,
                                                   quint8 sequence)
{
    QByteArray payload(kValidateSize, char(0));
    writeLe32(payload, 0, taskId);
    writeLe32(payload, 4, configCrc32);
    return buildCommandFrame(kValidateConfig, payload, sequence);
}

QByteArray BacpRelayTestCodec::buildStepSequenceEnd(quint32 taskId,
                                                    quint8 flags,
                                                    qint32 lastActualMv,
                                                    quint8 sequence)
{
    if (taskId == 0U)
        return QByteArray();
    QByteArray payload(kStepSeqEndSize, char(0));
    writeLe32(payload, 0, taskId);
    payload[4] = char(flags);
    writeLe32(payload, 8, quint32(lastActualMv));
    return buildCommandFrame(kStepSequenceEnd, payload, sequence);
}

QByteArray BacpRelayTestCodec::buildStopTest(quint32 taskId,
                                             quint8 reason,
                                             quint8 sequence)
{
    QByteArray payload(kStopSize, char(0));
    writeLe32(payload, 0, taskId);
    payload[4] = char(reason);
    return buildCommandFrame(kStopTest, payload, sequence);
}

QByteArray BacpRelayTestCodec::buildGetTestStatus(quint32 taskId,
                                                  quint8 sequence)
{
    QByteArray payload(kStatusSize, char(0));
    writeLe32(payload, 0, taskId);
    return buildCommandFrame(kGetTestStatus, payload, sequence);
}

void BacpRelayTestCodec::reset()
{
    m_receiveBuffer.clear();
}

BacpRelayTestCodec::DecodedFrames
BacpRelayTestCodec::process(const QByteArray &data)
{
    DecodedFrames decoded;
    if (data.isEmpty())
        return decoded;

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

        const quint8 command = quint8(frame.at(2));
        const quint8 flags = quint8(frame.at(6));
        if (command == kValidateConfigAck && (flags & 0x02U) != 0U
            && payloadLength == kValidateAckSize) {
            ValidationAck ack;
            ack.taskId = readLe32(frame, kHeaderSize);
            ack.configCrc32 = readLe32(frame, kHeaderSize + 4);
            ack.result = quint8(frame.at(kHeaderSize + 8));
            ack.state = quint8(frame.at(kHeaderSize + 9));
            ack.errorCode = readLe16(frame, kHeaderSize + 10);
            ack.detail = readLe32(frame, kHeaderSize + 12);
            ack.sequence = quint8(frame.at(7));
            decoded.validationAcks.append(ack);
        } else if (command == kStartTestAck && (flags & 0x02U) != 0U
            && payloadLength == kPayloadSize) {
            StartTestAck ack;
            ack.taskId = readLe32(frame, kHeaderSize);
            ack.testMode = quint8(frame.at(8));
            ack.result = quint8(frame.at(9));
            ack.sequence = quint8(frame.at(7));
            decoded.acknowledgements.append(ack);
        } else if (command == kMetricResult && payloadLength == kMetricResultSize) {
            MetricResult result;
            result.taskId = readLe32(frame, kHeaderSize);
            result.cycleIndex = readLe16(frame, kHeaderSize + 4);
            result.stepOrder = quint8(frame.at(kHeaderSize + 6));
            result.itemBit = quint8(frame.at(kHeaderSize + 7));
            result.channel = quint8(frame.at(kHeaderSize + 8));
            result.unit = quint8(frame.at(kHeaderSize + 9));
            result.valid = quint8(frame.at(kHeaderSize + 10));
            result.result = quint8(frame.at(kHeaderSize + 11));
            result.value = qint32(readLe32(frame, kHeaderSize + 12));
            result.timestampUs = readLe32(frame, kHeaderSize + 16);
            result.faultFlags = readLe32(frame, kHeaderSize + 20);
            decoded.metricResults.append(result);
        } else if (command == kStateChanged && payloadLength == kStateChangedSize) {
            StateChanged state;
            state.taskId = readLe32(frame, kHeaderSize);
            state.state = quint8(frame.at(kHeaderSize + 4));
            state.stepOrder = quint8(frame.at(kHeaderSize + 5));
            state.cycleIndex = readLe16(frame, kHeaderSize + 6);
            state.progressPermille = readLe16(frame, kHeaderSize + 8);
            state.result = quint8(frame.at(kHeaderSize + 10));
            state.reserved = quint8(frame.at(kHeaderSize + 11));
            state.timestampUs = readLe32(frame, kHeaderSize + 12);
            decoded.stateChanges.append(state);
        } else if (command == kTestFinished && payloadLength == kTestFinishedSize) {
            TestFinished finished;
            finished.taskId = readLe32(frame, kHeaderSize);
            finished.result = quint8(frame.at(kHeaderSize + 4));
            finished.finalState = quint8(frame.at(kHeaderSize + 5));
            finished.completedCycles = readLe16(frame, kHeaderSize + 6);
            finished.passMetricMask = readLe16(frame, kHeaderSize + 8);
            finished.failMetricMask = readLe16(frame, kHeaderSize + 10);
            finished.faultCode = readLe16(frame, kHeaderSize + 12);
            finished.reserved = readLe16(frame, kHeaderSize + 14);
            decoded.testFinished.append(finished);
        } else if (command == kPowerRequest && payloadLength == kPowerRequestSize) {
            PowerRequest request;
            request.taskId = readLe32(frame, kHeaderSize);
            request.requestId = readLe32(frame, kHeaderSize + 4);
            request.targetVoltageMv = qint32(readLe32(frame, kHeaderSize + 8));
            request.timeoutMs = readLe32(frame, kHeaderSize + 12);
            decoded.powerRequests.append(request);
        } else if (command == kFaultEvent && payloadLength == kFaultEventSize) {
            FaultEvent fault;
            fault.taskId = readLe32(frame, kHeaderSize);
            fault.faultCode = readLe16(frame, kHeaderSize + 4);
            fault.state = quint8(frame.at(kHeaderSize + 6));
            fault.stepOrder = quint8(frame.at(kHeaderSize + 7));
            fault.detail = readLe32(frame, kHeaderSize + 8);
            fault.cycleIndex = readLe16(frame, kHeaderSize + 12);
            fault.severity = quint8(frame.at(kHeaderSize + 14));
            fault.reserved = quint8(frame.at(kHeaderSize + 15));
            decoded.faultEvents.append(fault);
        }
    }
    return decoded;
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

quint32 BacpRelayTestCodec::crc32(const QByteArray &data)
{
    quint32 crc = 0xFFFFFFFFU;
    for (const char value : data) {
        crc ^= quint8(value);
        for (quint8 bit = 0U; bit < 8U; ++bit)
            crc = (crc & 1U) != 0U ? (crc >> 1U) ^ 0xEDB88320U
                                    : crc >> 1U;
    }
    return crc ^ 0xFFFFFFFFU;
}
