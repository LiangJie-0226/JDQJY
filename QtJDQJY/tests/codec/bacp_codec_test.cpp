/**
 * @file bacp_codec_test.cpp
 * @brief BACP 继电器测试编解码单元测试。
 */
#include "protocol/BacpRelayTestCodec.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QTextStream>

namespace {

bool expect(bool condition, const QString &message)
{
    if (!condition)
        QTextStream(stderr) << "FAIL: " << message << '\n';
    return condition;
}

quint16 crc16(const QByteArray &data)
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

void writeLe16(QByteArray &bytes, qsizetype offset, quint16 value)
{
    bytes[offset] = char(value & 0xFFU);
    bytes[offset + 1] = char((value >> 8U) & 0xFFU);
}

void writeLe32(QByteArray &bytes, qsizetype offset, quint32 value)
{
    bytes[offset] = char(value & 0xFFU);
    bytes[offset + 1] = char((value >> 8U) & 0xFFU);
    bytes[offset + 2] = char((value >> 16U) & 0xFFU);
    bytes[offset + 3] = char((value >> 24U) & 0xFFU);
}

QByteArray makeFrame(quint8 command,
                     const QByteArray &payload,
                     quint8 flags = 0U,
                     quint8 sequence = 0U,
                     quint8 param0 = 0U)
{
    QByteArray frame(18 + payload.size() + 2, char(0));
    frame[0] = char(0xBAU);
    frame[1] = char(0x01U);
    frame[2] = char(command);
    frame[5] = char(0xFFU);
    frame[6] = char(flags);
    frame[7] = char(sequence);
    frame[8] = char(param0);
    writeLe16(frame, 16, quint16(payload.size()));
    frame.replace(18, payload.size(), payload);
    const quint16 checksum = crc16(frame.first(frame.size() - 2));
    writeLe16(frame, frame.size() - 2, checksum);
    return frame;
}

bool testStartTestAck()
{
    QByteArray payload(8, char(0));
    writeLe32(payload, 0, 0x11223344U);
    writeLe32(payload, 4, 0xDEADBEEFU);
    const QByteArray frame = makeFrame(0xA2U, payload, 0x02U, 0x07U, 0x01U);

    BacpRelayTestCodec codec;
    const auto decoded = codec.process(frame);
    return expect(decoded.acknowledgements.size() == 1,
                  QStringLiteral("START_TEST_ACK 数量"))
        && expect(decoded.acknowledgements.first().taskId == 0x11223344U,
                  QStringLiteral("START_TEST_ACK taskId"))
        && expect(decoded.acknowledgements.first().testMode == 1U,
                  QStringLiteral("START_TEST_ACK mode"))
        && expect(decoded.acknowledgements.first().result == 0U,
                  QStringLiteral("START_TEST_ACK result"))
        && expect(decoded.acknowledgements.first().sequence == 0x07U,
                  QStringLiteral("START_TEST_ACK sequence"));
}

bool testMetricResult()
{
    QByteArray payload(24, char(0));
    writeLe32(payload, 0, 0x01020304U);
    writeLe16(payload, 4, 2U);
    payload[6] = 6U;
    payload[7] = 5U;
    payload[8] = 0U;
    payload[9] = 3U;
    payload[10] = 1U;
    payload[11] = 0U;
    writeLe32(payload, 12, 123456U);
    writeLe32(payload, 16, 8888U);
    writeLe32(payload, 20, 0x10U);
    const QByteArray frame = makeFrame(0x34U, payload);

    BacpRelayTestCodec codec;
    const auto decoded = codec.process(frame);
    return expect(decoded.metricResults.size() == 1,
                  QStringLiteral("METRIC_RESULT 数量"))
        && expect(decoded.metricResults.first().itemBit == 5U,
                  QStringLiteral("METRIC_RESULT itemBit"))
        && expect(decoded.metricResults.first().value == 123456,
                  QStringLiteral("METRIC_RESULT value"))
        && expect(decoded.metricResults.first().faultFlags == 0x10U,
                  QStringLiteral("METRIC_RESULT faultFlags"));
}

bool testStateChanged()
{
    QByteArray payload(16, char(0));
    writeLe32(payload, 0, 0x1001U);
    payload[4] = 6U;
    payload[5] = 4U;
    writeLe16(payload, 6, 3U);
    writeLe16(payload, 8, 500U);
    payload[10] = 0U;
    writeLe32(payload, 12, 12345U);
    const QByteArray frame = makeFrame(0x30U, payload);

    BacpRelayTestCodec codec;
    const auto decoded = codec.process(frame);
    return expect(decoded.stateChanges.size() == 1,
                  QStringLiteral("STATE_CHANGED 数量"))
        && expect(decoded.stateChanges.first().state == 6U,
                  QStringLiteral("STATE_CHANGED state"))
        && expect(decoded.stateChanges.first().stepOrder == 4U,
                  QStringLiteral("STATE_CHANGED stepOrder"))
        && expect(decoded.stateChanges.first().cycleIndex == 3U,
                  QStringLiteral("STATE_CHANGED cycleIndex"))
        && expect(decoded.stateChanges.first().progressPermille == 500U,
                  QStringLiteral("STATE_CHANGED progress"));
}

bool testTestFinished()
{
    QByteArray payload(16, char(0));
    writeLe32(payload, 0, 0x2002U);
    payload[4] = 2U;
    payload[5] = 9U;
    writeLe16(payload, 6, 5U);
    writeLe16(payload, 8, 0x0FFFU);
    writeLe16(payload, 10, 0x0010U);
    writeLe16(payload, 12, 0x0007U);
    const QByteArray frame = makeFrame(0x36U, payload);

    BacpRelayTestCodec codec;
    const auto decoded = codec.process(frame);
    return expect(decoded.testFinished.size() == 1,
                  QStringLiteral("TEST_FINISHED 数量"))
        && expect(decoded.testFinished.first().result == 2U,
                  QStringLiteral("TEST_FINISHED result"))
        && expect(decoded.testFinished.first().completedCycles == 5U,
                  QStringLiteral("TEST_FINISHED cycles"))
        && expect(decoded.testFinished.first().failMetricMask == 0x0010U,
                  QStringLiteral("TEST_FINISHED failMask"));
}

bool testPowerRequest()
{
    QByteArray payload(16, char(0));
    writeLe32(payload, 0, 0x3003U);
    writeLe32(payload, 4, 0xAAU);
    writeLe32(payload, 8, 24000U);
    writeLe32(payload, 12, 5000U);
    const QByteArray frame = makeFrame(0x31U, payload);

    BacpRelayTestCodec codec;
    const auto decoded = codec.process(frame);
    return expect(decoded.powerRequests.size() == 1,
                  QStringLiteral("POWER_REQUEST 数量"))
        && expect(decoded.powerRequests.first().requestId == 0xAAU,
                  QStringLiteral("POWER_REQUEST requestId"))
        && expect(decoded.powerRequests.first().targetVoltageMv == 24000,
                  QStringLiteral("POWER_REQUEST target"));
}

bool testFaultEvent()
{
    QByteArray payload(16, char(0));
    writeLe32(payload, 0, 0x4004U);
    writeLe16(payload, 4, 0x0102U);
    payload[6] = 10U;
    payload[7] = 8U;
    writeLe32(payload, 8, 0x12345678U);
    writeLe16(payload, 12, 2U);
    payload[14] = 1U;
    const QByteArray frame = makeFrame(0x35U, payload);

    BacpRelayTestCodec codec;
    const auto decoded = codec.process(frame);
    return expect(decoded.faultEvents.size() == 1,
                  QStringLiteral("FAULT_EVENT 数量"))
        && expect(decoded.faultEvents.first().faultCode == 0x0102U,
                  QStringLiteral("FAULT_EVENT code"))
        && expect(decoded.faultEvents.first().severity == 1U,
                  QStringLiteral("FAULT_EVENT severity"));
}

bool testBuildPowerApplied()
{
    const QByteArray frame = BacpRelayTestCodec::buildPowerApplied(
        0x5005U, 0xBBU, 24000, 23980, 1U, 9U);
    if (!expect(frame.size() == 18 + 20 + 2,
                QStringLiteral("POWER_APPLIED 帧长")))
        return false;
    if (!expect(quint8(frame.at(2)) == 0x25U,
                QStringLiteral("POWER_APPLIED 命令")))
        return false;
    const quint16 payloadLength = quint16(quint8(frame.at(16)))
        | (quint16(quint8(frame.at(17))) << 8U);
    return expect(payloadLength == 20U
                      && quint8(frame.at(18 + 16)) == 1U,
                  QStringLiteral("POWER_APPLIED 负载/结果"));
}

bool testBuildControlCommands()
{
    const QByteArray validate = BacpRelayTestCodec::buildValidateConfig(
        0x6006U, 0x12345678U, 0x0AU);
    if (!expect(validate.size() == 18 + 8 + 2
                    && quint8(validate.at(2)) == 0x21U,
                QStringLiteral("VALIDATE_CONFIG 帧")))
        return false;

    const QByteArray stop = BacpRelayTestCodec::buildStopTest(
        0x6006U, 1U, 0x0BU);
    if (!expect(stop.size() == 18 + 8 + 2
                    && quint8(stop.at(2)) == 0x23U
                    && quint8(stop.at(18 + 4)) == 1U,
                QStringLiteral("STOP_TEST 帧")))
        return false;

    const QByteArray status = BacpRelayTestCodec::buildGetTestStatus(
        0x6006U, 0x0CU);
    if (!expect(status.size() == 18 + 4 + 2
                    && quint8(status.at(2)) == 0x24U,
                QStringLiteral("GET_TEST_STATUS 帧")))
        return false;
    return true;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication application(argc, argv);
    if (!testStartTestAck()
        || !testMetricResult()
        || !testStateChanged()
        || !testTestFinished()
        || !testPowerRequest()
        || !testFaultEvent()
        || !testBuildPowerApplied()
        || !testBuildControlCommands()) {
        return 1;
    }
    QTextStream(stdout)
        << "PASS: BacpRelayTestCodec unit verification\n";
    return 0;
}
