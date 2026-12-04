/**
 * @file BacpProtocolFormatter.cpp
 * @brief BACP通信日志格式化实现。
 *
 * BACP V1通用帧结构（多字节整数均为小端序）：
 *   0      magic       固定0xBA；
 *   1      version     当前为0x01；
 *   2      command     命令字；
 *   3..4   slaveId     从机编号；
 *   5      channel     业务通道，0xFF表示全局；
 *   6      flags       bit0要求应答，bit1表示应答帧；
 *   7      sequence    请求与应答匹配序号；
 *   8..15  params[8]   命令快速参数；
 *   16..17 payloadLen  载荷长度；
 *   18..N  payload     命令载荷；
 *   N+1..N+2 crc16     CRC-16/MODBUS，低字节在前。
 */
#include "BacpProtocolFormatter.h"

#include <QStringList>

namespace {
constexpr quint8 kMagic = 0xBAU;              ///< BACP同步字。
constexpr quint8 kVersion = 0x01U;            ///< 当前协议版本。
constexpr quint8 kHeartbeat = 0x10U;          ///< 客户端心跳命令。
constexpr quint8 kHeartbeatAck = 0x11U;       ///< 服务端心跳应答命令。
constexpr quint8 kSetTestConfig = 0x20U;      ///< 下发本次任务配置与指标阈值。
constexpr quint8 kStartTest = 0x22U;          ///< 开始继电器试验命令。
constexpr quint8 kMetricResult = 0x34U;       ///< MCU异步上报单项指标结果。
constexpr quint8 kStartTestAck = 0xA2U;       ///< 开始试验即时应答。
constexpr qsizetype kHeaderSize = 18;         ///< 通用帧头长度。
constexpr qsizetype kCrcSize = 2;             ///< CRC字段长度。
constexpr quint16 kMaximumPayload = 2048U;    ///< 合法载荷长度上限。

/** @brief 从已完成长度检查的字节串读取小端16位整数。 */
quint16 readLe16(const QByteArray &bytes, qsizetype offset)
{
    return quint16(quint8(bytes.at(offset)))
        | (quint16(quint8(bytes.at(offset + 1))) << 8U);
}

/** @brief 从已完成长度检查的字节串读取小端32位整数。 */
quint32 readLe32(const QByteArray &bytes, qsizetype offset)
{
    return quint32(quint8(bytes.at(offset)))
        | (quint32(quint8(bytes.at(offset + 1))) << 8U)
        | (quint32(quint8(bytes.at(offset + 2))) << 16U)
        | (quint32(quint8(bytes.at(offset + 3))) << 24U);
}

/** @brief 计算BACP使用的CRC-16/MODBUS校验值。 */
quint16 crc16(const QByteArray &bytes)
{
    quint16 crc = 0xFFFFU;
    for (const char value : bytes) {
        crc ^= quint8(value);
        for (quint8 bit = 0U; bit < 8U; ++bit)
            crc = (crc & 1U) != 0U ? quint16((crc >> 1U) ^ 0xA001U)
                                   : quint16(crc >> 1U);
    }
    return crc;
}

/** @brief 返回命令字对应的稳定中文名称。 */
QString commandName(quint8 command)
{
    switch (command) {
    case kHeartbeat:    return QStringLiteral("心跳请求 HEARTBEAT");
    case kHeartbeatAck: return QStringLiteral("心跳应答 HEARTBEAT_ACK");
    case kSetTestConfig:return QStringLiteral("设置试验配置 SET_TEST_CONFIG");
    case kStartTest:    return QStringLiteral("开始试验 START_TEST");
    case kMetricResult: return QStringLiteral("指标结果 METRIC_RESULT");
    case kStartTestAck: return QStringLiteral("开始试验应答 START_TEST_ACK");
    case 0x21U:         return QStringLiteral("校验试验配置 VALIDATE_CONFIG");
    case 0x23U:         return QStringLiteral("停止试验 STOP_TEST");
    case 0x24U:         return QStringLiteral("查询试验状态 GET_TEST_STATUS");
    case 0x25U:         return QStringLiteral("电源到位 POWER_APPLIED");
    case 0x26U:         return QStringLiteral("设置试验计划 SET_TEST_PLAN");
    case 0x27U:         return QStringLiteral("步进扫描结束 STEP_SEQUENCE_END");
    case 0x30U:         return QStringLiteral("状态变更 STATE_CHANGED");
    case 0x31U:         return QStringLiteral("电源请求 POWER_REQUEST");
    case 0x32U:         return QStringLiteral("采样快照 SAMPLE_SNAPSHOT");
    case 0x33U:         return QStringLiteral("触点事件 CONTACT_EVENT");
    case 0x35U:         return QStringLiteral("故障事件 FAULT_EVENT");
    case 0x36U:         return QStringLiteral("试验结束 TEST_FINISHED");
    case 0xA1U:         return QStringLiteral("校验配置应答 VALIDATE_CONFIG_ACK");
    default:            return QStringLiteral("未知命令");
    }
}

/** @brief 返回协议test_mode取值对应的试验模式名称。 */
QString testModeName(quint8 mode)
{
    switch (mode) {
    case 1U: return QStringLiteral("步进升降压");
    case 2U: return QStringLiteral("24V额定综合");
    case 3U: return QStringLiteral("24V老化");
    default: return QStringLiteral("未定义");
    }
}

/** @brief 格式化一帧已经完成边界检查的完整BACP报文。 */
QString describeFrame(const QByteArray &frame, quint16 payloadLength)
{
    const quint8 command = quint8(frame.at(2));
    const quint8 channel = quint8(frame.at(5));
    const quint8 flags = quint8(frame.at(6));
    const quint8 sequence = quint8(frame.at(7));
    const quint16 receivedCrc = readLe16(frame, frame.size() - kCrcSize);
    const bool crcValid = crc16(frame.first(frame.size() - kCrcSize)) == receivedCrc;

    const QString commandHex = QString::number(command, 16)
                                   .rightJustified(2, QLatin1Char('0')).toUpper();
    const QString flagsHex = QString::number(flags, 16)
                                 .rightJustified(2, QLatin1Char('0')).toUpper();
    const QString channelHex = QString::number(channel, 16)
                                   .rightJustified(2, QLatin1Char('0')).toUpper();
    const QString channelText = channel == 0xFFU
        ? QStringLiteral("全局")
        : QString::number(channel);
    const QString flagText = (flags & 0x02U) != 0U
        ? QStringLiteral("回复帧")
        : ((flags & 0x01U) != 0U ? QStringLiteral("要求回复") : QStringLiteral("普通帧"));

    /* 原始字节后紧跟方括号中文含义，便于现场直接对照逻辑分析数据。 */
    QStringList lines;
    lines << QStringLiteral("BA[包头] 01[版本:V1] %1[命令:%2]")
                 .arg(commandHex, commandName(command));
    lines << QStringLiteral("%1[从机ID:%2] %3[通道:%4] %5[标志:%6] %7[序号:%8]")
                 .arg(QString::fromLatin1(frame.mid(3, 2).toHex(' ').toUpper()))
                 .arg(readLe16(frame, 3))
                 .arg(channelHex, channelText, flagsHex, flagText)
                 .arg(QString::number(sequence, 16)
                          .rightJustified(2, QLatin1Char('0')).toUpper())
                 .arg(sequence);

    if ((command == kStartTest || command == kStartTestAck) && payloadLength >= 8U) {
        const quint8 mode = quint8(frame.at(8));
        QString parameterLine = QStringLiteral("%1[模式:%2(%3)]")
                                    .arg(QString::number(mode, 16)
                                             .rightJustified(2, QLatin1Char('0')).toUpper(),
                                         testModeName(mode))
                                    .arg(mode);
        if (command == kStartTestAck) {
            const quint8 result = quint8(frame.at(9));
            parameterLine += QStringLiteral(" %1[回复结果:%2] 00 00 00 00 00 00[保留参数]")
                                 .arg(QString::number(result, 16)
                                          .rightJustified(2, QLatin1Char('0')).toUpper(),
                                      result == 0U
                                          ? QStringLiteral("已受理")
                                          : QStringLiteral("拒绝(%1)").arg(result));
        } else {
            parameterLine += QStringLiteral(" 00 00 00 00 00 00 00[保留参数]");
        }
        lines << parameterLine;
        lines << QStringLiteral("%1[载荷长度:%2字节]")
                     .arg(QString::fromLatin1(frame.mid(16, 2).toHex(' ').toUpper()))
                     .arg(payloadLength);
        lines << QStringLiteral("%1[任务号:%2]")
                     .arg(QString::fromLatin1(frame.mid(kHeaderSize, 4).toHex(' ').toUpper()))
                     .arg(readLe32(frame, kHeaderSize));
        if (command == kStartTest) {
            lines << QStringLiteral("%1[配置CRC32:0x%2]")
                         .arg(QString::fromLatin1(frame.mid(kHeaderSize + 4, 4)
                                                      .toHex(' ').toUpper()),
                              QString::number(readLe32(frame, kHeaderSize + 4), 16)
                                  .rightJustified(8, QLatin1Char('0')).toUpper());
        } else {
            lines << QStringLiteral("%1[保留载荷]")
                         .arg(QString::fromLatin1(frame.mid(kHeaderSize + 4, 4)
                                                      .toHex(' ').toUpper()));
        }
    } else if (command == kHeartbeat || command == kHeartbeatAck) {
        lines << QStringLiteral("%1[板卡号:%2] 00 00 00 00 00 00 00[保留参数]")
                     .arg(QString::number(quint8(frame.at(8)), 16)
                              .rightJustified(2, QLatin1Char('0')).toUpper())
                     .arg(quint8(frame.at(8)));
        lines << QStringLiteral("%1[载荷长度:%2字节]")
                     .arg(QString::fromLatin1(frame.mid(16, 2).toHex(' ').toUpper()))
                     .arg(payloadLength);
    } else {
        lines << QStringLiteral("%1[参数]")
                     .arg(QString::fromLatin1(frame.mid(8, 8).toHex(' ').toUpper()));
        lines << QStringLiteral("%1[载荷长度:%2字节]")
                     .arg(QString::fromLatin1(frame.mid(16, 2).toHex(' ').toUpper()))
                     .arg(payloadLength);
    }

    lines << QStringLiteral("%1[CRC16:0x%2 %3]")
                 .arg(QString::fromLatin1(frame.right(2).toHex(' ').toUpper()),
                      QString::number(receivedCrc, 16)
                          .rightJustified(4, QLatin1Char('0')).toUpper(),
                      crcValid ? QStringLiteral("正常") : QStringLiteral("错误"));

    return lines.join(QStringLiteral("\n"));
}
}

QList<BacpProtocolFrameInfo> BacpProtocolFormatter::inspect(const QByteArray &data)
{
    QList<BacpProtocolFrameInfo> frames;
    qsizetype cursor = 0;
    while (cursor < data.size()) {
        const qsizetype magicIndex = data.indexOf(char(kMagic), cursor);
        if (magicIndex < 0) {
            BacpProtocolFrameInfo rawInfo;
            rawInfo.commandName = QStringLiteral("非BACP数据");
            rawInfo.result = QStringLiteral("无法按BACP解析");
            rawInfo.crcStatus = QStringLiteral("—");
            rawInfo.rawFrame = data.mid(cursor);
            rawInfo.fields.append({QStringLiteral("—"),
                                   QString::fromLatin1(rawInfo.rawFrame.toHex(' ').toUpper()),
                                   QStringLiteral("原始数据"),
                                   QStringLiteral("未找到BA同步字")});
            frames.append(rawInfo);
            break;
        }
        if (magicIndex > cursor) {
            BacpProtocolFrameInfo prefixInfo;
            prefixInfo.commandName = QStringLiteral("帧前数据");
            prefixInfo.result = QStringLiteral("已跳过");
            prefixInfo.crcStatus = QStringLiteral("—");
            prefixInfo.rawFrame = data.mid(cursor, magicIndex - cursor);
            prefixInfo.fields.append({QStringLiteral("—"),
                                      QString::fromLatin1(prefixInfo.rawFrame.toHex(' ').toUpper()),
                                      QStringLiteral("帧前数据"),
                                      QStringLiteral("不属于BACP帧")});
            frames.append(prefixInfo);
        }

        const qsizetype remaining = data.size() - magicIndex;
        if (remaining < kHeaderSize) {
            BacpProtocolFrameInfo partialInfo;
            partialInfo.commandName = QStringLiteral("BACP分片");
            partialInfo.result = QStringLiteral("帧头未完整");
            partialInfo.crcStatus = QStringLiteral("未完成");
            partialInfo.rawFrame = data.mid(magicIndex);
            partialInfo.fields.append({QStringLiteral("0-%1").arg(remaining - 1),
                                       QString::fromLatin1(partialInfo.rawFrame.toHex(' ').toUpper()),
                                       QStringLiteral("TCP分片"),
                                       QStringLiteral("当前%1字节，帧头至少18字节").arg(remaining)});
            frames.append(partialInfo);
            break;
        }

        const quint16 payloadLength = readLe16(data, magicIndex + 16);
        if (payloadLength > kMaximumPayload) {
            BacpProtocolFrameInfo invalidInfo;
            invalidInfo.commandName = QStringLiteral("BACP异常帧");
            invalidInfo.result = QStringLiteral("载荷长度非法");
            invalidInfo.crcStatus = QStringLiteral("未校验");
            invalidInfo.rawFrame = data.mid(magicIndex, kHeaderSize);
            invalidInfo.fields.append({QStringLiteral("16-17"),
                                       QString::fromLatin1(invalidInfo.rawFrame.mid(16, 2)
                                                              .toHex(' ').toUpper()),
                                       QStringLiteral("载荷长度"),
                                       QStringLiteral("%1字节，超过上限").arg(payloadLength)});
            frames.append(invalidInfo);
            cursor = magicIndex + 1;
            continue;
        }

        const qsizetype frameLength = kHeaderSize + payloadLength + kCrcSize;
        if (remaining < frameLength) {
            BacpProtocolFrameInfo partialInfo;
            partialInfo.commandName = QStringLiteral("BACP分片");
            partialInfo.result = QStringLiteral("等待后续TCP数据");
            partialInfo.crcStatus = QStringLiteral("未完成");
            partialInfo.rawFrame = data.mid(magicIndex);
            partialInfo.fields.append({QStringLiteral("0-%1").arg(remaining - 1),
                                       QString::fromLatin1(partialInfo.rawFrame.toHex(' ').toUpper()),
                                       QStringLiteral("TCP分片"),
                                       QStringLiteral("当前%1字节，完整帧需要%2字节")
                                           .arg(remaining).arg(frameLength)});
            frames.append(partialInfo);
            break;
        }

        const QByteArray frame = data.mid(magicIndex, frameLength);
        const quint8 command = quint8(frame.at(2));
        const quint8 flags = quint8(frame.at(6));
        const quint8 mode = quint8(frame.at(8));
        const quint16 receivedCrc = readLe16(frame, frame.size() - kCrcSize);
        const bool crcValid = crc16(frame.first(frame.size() - kCrcSize)) == receivedCrc;
        auto raw = [&frame](qsizetype offset, qsizetype length) {
            return QString::fromLatin1(frame.mid(offset, length).toHex(' ').toUpper());
        };

        BacpProtocolFrameInfo info;
        info.commandName = commandName(command);
        info.testMode = (command == kStartTest || command == kStartTestAck)
            ? QStringLiteral("%1(%2)").arg(testModeName(mode)).arg(mode)
            : QString();
        if (command == kStartTestAck) {
            const quint8 resultCode = quint8(frame.at(9));
            info.result = resultCode == 0U
                ? QStringLiteral("已受理")
                : QStringLiteral("拒绝(%1)").arg(resultCode);
        } else if ((flags & 0x01U) != 0U) {
            info.result = QStringLiteral("要求回复");
        } else if ((flags & 0x02U) != 0U) {
            info.result = QStringLiteral("回复帧");
        } else {
            info.result = QStringLiteral("普通帧");
        }
        info.crcStatus = crcValid ? QStringLiteral("正常") : QStringLiteral("错误");
        info.rawFrame = frame;
        info.fields = {
            {QStringLiteral("0"), raw(0, 1), QStringLiteral("包头"), QStringLiteral("BACP同步字")},
            {QStringLiteral("1"), raw(1, 1), QStringLiteral("版本"), QStringLiteral("V%1").arg(quint8(frame.at(1)))},
            {QStringLiteral("2"), raw(2, 1), QStringLiteral("命令"), info.commandName},
            {QStringLiteral("3-4"), raw(3, 2), QStringLiteral("从机ID"), QString::number(readLe16(frame, 3))},
            {QStringLiteral("5"), raw(5, 1), QStringLiteral("通道"), quint8(frame.at(5)) == 0xFFU ? QStringLiteral("全局") : QString::number(quint8(frame.at(5)))},
            {QStringLiteral("6"), raw(6, 1), QStringLiteral("标志"), (flags & 0x02U) != 0U ? QStringLiteral("回复帧") : ((flags & 0x01U) != 0U ? QStringLiteral("要求回复") : QStringLiteral("普通帧"))},
            {QStringLiteral("7"), raw(7, 1), QStringLiteral("序号"), QString::number(quint8(frame.at(7)))},
            {QStringLiteral("8-15"), raw(8, 8), QStringLiteral("参数"), QStringLiteral("命令参数区")},
            {QStringLiteral("16-17"), raw(16, 2), QStringLiteral("载荷长度"), QStringLiteral("%1字节").arg(payloadLength)}
        };

        if (command == kStartTest || command == kStartTestAck) {
            info.fields[7].parsedValue = QStringLiteral("模式=%1；%2")
                                             .arg(info.testMode,
                                                  command == kStartTestAck
                                                      ? QStringLiteral("结果=%1").arg(info.result)
                                                      : QStringLiteral("其余保留"));
            info.fields.append({QStringLiteral("18-21"), raw(18, 4),
                                QStringLiteral("任务号"),
                                QString::number(readLe32(frame, 18))});
            info.fields.append({QStringLiteral("22-25"), raw(22, 4),
                                command == kStartTest ? QStringLiteral("配置CRC32")
                                                      : QStringLiteral("保留载荷"),
                                command == kStartTest
                                    ? QStringLiteral("0x%1").arg(QString::number(readLe32(frame, 22), 16)
                                                                      .rightJustified(8, QLatin1Char('0')).toUpper())
                                    : QStringLiteral("保留")});
        } else if (payloadLength > 0U) {
            info.fields.append({QStringLiteral("18-%1").arg(17 + payloadLength),
                                raw(18, payloadLength), QStringLiteral("载荷"),
                                QStringLiteral("%1字节").arg(payloadLength)});
        }
        info.fields.append({QStringLiteral("%1-%2").arg(frameLength - 2).arg(frameLength - 1),
                            raw(frameLength - 2, 2), QStringLiteral("CRC16/MODBUS"),
                            QStringLiteral("0x%1，%2")
                                .arg(QString::number(receivedCrc, 16)
                                         .rightJustified(4, QLatin1Char('0')).toUpper(),
                                     info.crcStatus)});
        frames.append(info);
        cursor = magicIndex + frameLength;
    }
    return frames;
}

QString BacpProtocolFormatter::describe(const QByteArray &data)
{
    if (data.isEmpty())
        return QStringLiteral("协议=无数据");

    QStringList descriptions;
    qsizetype cursor = 0;
    while (cursor < data.size()) {
        const qsizetype magicIndex = data.indexOf(char(kMagic), cursor);
        if (magicIndex < 0) {
            descriptions << QStringLiteral("非BACP原始数据=%1B").arg(data.size() - cursor);
            break;
        }
        if (magicIndex > cursor)
            descriptions << QStringLiteral("BACP帧前存在原始数据=%1B").arg(magicIndex - cursor);

        const qsizetype remaining = data.size() - magicIndex;
        if (remaining < kHeaderSize) {
            descriptions << QStringLiteral("BACP分片=帧头未完整（当前%1B，至少需要%2B）")
                                .arg(remaining).arg(kHeaderSize);
            break;
        }
        if (quint8(data.at(magicIndex + 1)) != kVersion) {
            descriptions << QStringLiteral("BACP版本不支持=0x%1")
                                .arg(QString::number(quint8(data.at(magicIndex + 1)), 16)
                                         .rightJustified(2, QLatin1Char('0')).toUpper());
            cursor = magicIndex + 1;
            continue;
        }

        const quint16 payloadLength = readLe16(data, magicIndex + 16);
        if (payloadLength > kMaximumPayload) {
            descriptions << QStringLiteral("BACP载荷长度非法=%1B").arg(payloadLength);
            cursor = magicIndex + 1;
            continue;
        }
        const qsizetype frameLength = kHeaderSize + payloadLength + kCrcSize;
        if (remaining < frameLength) {
            descriptions << QStringLiteral("BACP分片=报文未完整（当前%1B，完整帧需要%2B）")
                                .arg(remaining).arg(frameLength);
            break;
        }

        descriptions << describeFrame(data.mid(magicIndex, frameLength), payloadLength);
        cursor = magicIndex + frameLength;
    }
    return descriptions.join(QStringLiteral("\n"));
}
