/**
 * @file bacp_codec_test.cpp
 * @brief BACP 继电器测试编解码单元测试。
 */
#include "protocol/BacpRelayTestCodec.h"
#include "protocol/BacpRelayTestPlanCodec.h"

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

quint32 crc32(const QByteArray &data)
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

bool testValidationAck()
{
    QByteArray payload(16, char(0));
    writeLe32(payload, 0, 0x77889900U);
    writeLe32(payload, 4, 0x12345678U);
    payload[8] = 0U;
    payload[9] = 2U;
    writeLe16(payload, 10, 0U);
    const QByteArray frame = makeFrame(0xA1U, payload, 0x02U, 0x55U, 2U);
    BacpRelayTestCodec codec;
    const auto decoded = codec.process(frame);
    return expect(decoded.validationAcks.size() == 1,
                  QStringLiteral("VALIDATE_CONFIG_ACK 数量"))
        && expect(decoded.validationAcks.first().accepted(),
                  QStringLiteral("VALIDATE_CONFIG_ACK 结果"))
        && expect(decoded.validationAcks.first().sequence == 0x55U,
                  QStringLiteral("VALIDATE_CONFIG_ACK 序号"));
}

bool testPlanEncoding()
{
    RelayTestProfile profile;
    profile.caseRule.mode = RelayCaseRule::Mode::Aging;
    profile.caseRule.ratedVoltageMv = 24000;
    profile.caseRule.cycleCount = 5;
    profile.workflow.hasCycle = true;
    profile.workflow.cycleFirstOrder = 3;
    profile.workflow.cycleLastOrder = 5;
    const auto appendStep = [&profile](int order, const QString &code,
                                       const QString &owner, int state,
                                       bool inCycle) {
        RelayWorkflowStep step;
        step.order = order;
        step.code = code;
        step.owner = owner;
        step.state = state;
        step.inCycle = inCycle;
        profile.workflow.steps.append(step);
    };
    RelayWorkflowStep power;
    power.order = 1;
    power.code = QStringLiteral("SET_POWER");
    power.owner = QStringLiteral("Qt");
    power.parameters.insert(QStringLiteral("targetSource"),
                            QStringLiteral("ratedVoltageMv"));
    profile.workflow.steps.append(power);
    appendStep(2, QStringLiteral("SET_K0"), QStringLiteral("MCU"), 1, false);
    appendStep(3, QStringLiteral("SET_NMOS"), QStringLiteral("MCU"), 1, true);
    appendStep(4, QStringLiteral("MEASURE_METRICS"), QStringLiteral("MCU"), -1, true);
    appendStep(5, QStringLiteral("SET_NMOS"), QStringLiteral("MCU"), 0, true);

    quint32 planCrc = 0U;
    QString error;
    const QByteArray frame = BacpRelayTestPlanCodec::buildSetTestPlan(
        0x10203040U, profile, 7U, &planCrc, &error);
    if (!expect(!frame.isEmpty(), QStringLiteral("AGING计划编码：%1").arg(error)))
        return false;
    const quint16 payloadLength = quint16(quint8(frame.at(16)))
        | (quint16(quint8(frame.at(17))) << 8U);
    const QByteArray payload = frame.mid(18, payloadLength);
    const quint32 encodedCrc = quint32(quint8(payload.at(payload.size() - 4)))
        | (quint32(quint8(payload.at(payload.size() - 3))) << 8U)
        | (quint32(quint8(payload.at(payload.size() - 2))) << 16U)
        | (quint32(quint8(payload.at(payload.size() - 1))) << 24U);
    bool passed = expect(quint8(payload.at(6)) == 6U,
                         QStringLiteral("AGING自动补充安全收尾步骤"))
        && expect(encodedCrc == planCrc
                      && planCrc == crc32(payload.first(payload.size() - 4)),
                  QStringLiteral("计划CRC-32/ISO-HDLC覆盖范围"));

    // XML解析后的轮次在配置与计划中必须一致，覆盖跨字节数值和uint16上限。
    for (quint16 count : {quint16(1U), quint16(5U), quint16(256U), quint16(65535U)}) {
        profile.caseRule.cycleCount = count;
        BacpRelayTestCodec::TestConfig config;
        config.taskId = 0x10203040U;
        config.testMode = 3U;
        config.contactGroups = 4U;
        config.cycleCount = profile.caseRule.cycleCount;
        config.cycleDelayMs = quint32(500U + count);
        const QByteArray configFrame = BacpRelayTestCodec::buildTestConfig(
            config, 7U, nullptr);
        const QByteArray cyclePlanFrame = BacpRelayTestPlanCodec::buildSetTestPlan(
            config.taskId, profile, 7U, nullptr, &error);
        if (!expect(configFrame.size() >= 18 + 62 + 2
                        && cyclePlanFrame.size() >= 18 + 12 + 2,
                    QStringLiteral("cycleCount=%1 配置/计划编码成功").arg(count)))
            return false;
        const auto readCount = [](const QByteArray &frame, qsizetype offset) {
            return quint16(quint8(frame.at(18 + offset)))
                | (quint16(quint8(frame.at(18 + offset + 1))) << 8U);
        };
        const quint32 encodedDelay = quint32(quint8(configFrame.at(18 + 44)))
            | (quint32(quint8(configFrame.at(18 + 45))) << 8U)
            | (quint32(quint8(configFrame.at(18 + 46))) << 16U)
            | (quint32(quint8(configFrame.at(18 + 47))) << 24U);
        passed = expect(readCount(configFrame, 60) == count
                            && readCount(cyclePlanFrame, 10) == count,
                        QStringLiteral("cycleCount=%1 配置/计划均按LE16传递").arg(count))
            && expect(encodedDelay == config.cycleDelayMs,
                      QStringLiteral("cycleCount=%1 轮询间隔按LE32@44传递").arg(count))
            && passed;
    }

    /* 额定模式：验证显式安全收尾的九步计划能够独立编码。 */
    RelayTestProfile rated;
    rated.caseRule.mode = RelayCaseRule::Mode::Rated;
    rated.caseRule.ratedVoltageMv = 24000;
    rated.caseRule.cycleCount = 1;
    const QStringList ratedCodes = {
        QStringLiteral("SAFE_CHECK"), QStringLiteral("SET_POWER"),
        QStringLiteral("ARM_ACQUISITION"), QStringLiteral("SET_K0"),
        QStringLiteral("SET_NMOS"), QStringLiteral("MEASURE_PICKUP"),
        QStringLiteral("SET_NMOS"), QStringLiteral("MEASURE_RELEASE"),
        QStringLiteral("SAFE_FINISH")};
    for (int index = 0; index < ratedCodes.size(); ++index) {
        RelayWorkflowStep step;
        step.order = index + 1;
        step.code = ratedCodes.at(index);
        step.owner = step.code == QStringLiteral("SET_POWER")
            ? QStringLiteral("Qt") : QStringLiteral("MCU");
        if (step.code == QStringLiteral("SAFE_FINISH"))
            step.owner = QStringLiteral("Qt+MCU");
        if (step.code == QStringLiteral("SET_POWER"))
            step.parameters.insert(QStringLiteral("voltageSource"),
                                   QStringLiteral("ratedVoltageMv"));
        if (step.code == QStringLiteral("SET_K0"))
            step.state = 1;
        if (step.code == QStringLiteral("SET_NMOS"))
            step.state = index == 4 ? 1 : 0;
        rated.workflow.steps.append(step);
    }
    const QByteArray ratedFrame = BacpRelayTestPlanCodec::buildSetTestPlan(
        0x10203041U, rated, 8U, nullptr, &error);
    passed = expect(!ratedFrame.isEmpty(),
                    QStringLiteral("RATED计划编码：%1").arg(error)) && passed;

    /* 步进模式：验证起始/步长参数和MCU保持电压动作可以编码。 */
    RelayTestProfile stepUp;
    stepUp.caseRule.mode = RelayCaseRule::Mode::StepUp;
    stepUp.caseRule.startVoltageMv = 0;
    stepUp.caseRule.maxVoltageMv = 24000;
    stepUp.caseRule.stepVoltageMv = 100;
    stepUp.caseRule.cycleCount = 1;
    const QStringList stepCodes = {
        QStringLiteral("SAFE_CHECK"), QStringLiteral("SET_POWER"),
        QStringLiteral("ARM_ACQUISITION"), QStringLiteral("SET_K0"),
        QStringLiteral("SET_NMOS"), QStringLiteral("LOOP_STEP_VOLTAGE"),
        QStringLiteral("CAPTURE_PICKUP_VOLTAGE"), QStringLiteral("SET_NMOS"),
        QStringLiteral("CAPTURE_RELEASE_VOLTAGE"),
        QStringLiteral("CALCULATE_HOLD_VOLTAGE"),
        QStringLiteral("SAFE_FINISH")};
    for (int index = 0; index < stepCodes.size(); ++index) {
        RelayWorkflowStep step;
        step.order = index + 1;
        step.code = stepCodes.at(index);
        step.owner = step.code == QStringLiteral("SET_POWER")
            || step.code == QStringLiteral("LOOP_STEP_VOLTAGE")
            ? QStringLiteral("Qt") : QStringLiteral("MCU");
        if (step.code == QStringLiteral("SAFE_FINISH"))
            step.owner = QStringLiteral("Qt+MCU");
        if (step.code == QStringLiteral("SET_POWER"))
            step.parameters.insert(QStringLiteral("voltageSource"),
                                   QStringLiteral("startVoltageMv"));
        if (step.code == QStringLiteral("LOOP_STEP_VOLTAGE")) {
            step.parameters.insert(QStringLiteral("startSource"),
                                   QStringLiteral("startVoltageMv"));
            step.parameters.insert(QStringLiteral("stepSource"),
                                   QStringLiteral("stepVoltageMv"));
        }
        if (step.code == QStringLiteral("CALCULATE_HOLD_VOLTAGE"))
            step.parameters.insert(QStringLiteral("formula"),
                QStringLiteral("lastStableBeforeRelease"));
        if (step.code == QStringLiteral("SET_K0"))
            step.state = 1;
        if (step.code == QStringLiteral("SET_NMOS"))
            step.state = index == 4 ? 1 : 0;
        stepUp.workflow.steps.append(step);
    }
    const QByteArray stepFrame = BacpRelayTestPlanCodec::buildSetTestPlan(
        0x10203042U, stepUp, 9U, nullptr, &error);
    passed = expect(!stepFrame.isEmpty(),
                    QStringLiteral("STEP_UP计划编码：%1").arg(error)) && passed;
    return passed;
}

bool testBadFrameCrcRejected()
{
    QByteArray frame = makeFrame(0x30U, QByteArray(16, char(0)));
    frame[frame.size() - 1] = char(quint8(frame.back()) ^ 0x80U);
    BacpRelayTestCodec codec;
    return expect(codec.process(frame).stateChanges.isEmpty(),
                  QStringLiteral("错误CRC帧必须被丢弃"));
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

/** 保持电压区间双帧：bit3 通道0xFE/0xFD 透传，Qt按通道区分LO/HI。 */
bool testHoldRangeMetricResult()
{
    QByteArray low(24, char(0));
    writeLe32(low, 0, 0x11223344U);
    low[7] = 3U;                       /* itemBit = 保持电压 */
    low[8] = 0xFEU;                    /* 通道 = 区间低值 */
    low[10] = 1U;
    writeLe32(low, 12, 3483653U);      /* 释放电压端 */

    QByteArray high(24, char(0));
    writeLe32(high, 0, 0x11223344U);
    high[7] = 3U;
    high[8] = 0xFDU;                   /* 通道 = 区间高值 */
    high[10] = 1U;
    writeLe32(high, 12, 5461266U);    /* 吸合电压端 */

    BacpRelayTestCodec codec;
    const auto decoded = codec.process(makeFrame(0x34U, low)
                                       + makeFrame(0x34U, high));
    if (!expect(decoded.metricResults.size() == 2,
                QStringLiteral("保持区间双帧数量")))
        return false;
    const bool lowOk = decoded.metricResults.at(0).channel == 0xFEU
        && decoded.metricResults.at(0).value == 3483653U;
    const bool highOk = decoded.metricResults.at(1).channel == 0xFDU
        && decoded.metricResults.at(1).value == 5461266U;
    return expect(lowOk, QStringLiteral("保持区间低值帧通道/取值"))
        && expect(highOk, QStringLiteral("保持区间高值帧通道/取值"));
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

    /* 模式1 Qt主控扫描：taskId=0必须拒绝；正常帧校验命令字、flags与实测值。 */
    if (!expect(BacpRelayTestCodec::buildStepSequenceEnd(0U, 0U, 0, 1U).isEmpty(),
                QStringLiteral("STEP_SEQUENCE_END 零任务号拒绝")))
        return false;
    const QByteArray seqEnd = BacpRelayTestCodec::buildStepSequenceEnd(
        0x7007U, 0U, -123, 0x0DU);
    const quint32 seqEndTaskId = quint32(quint8(seqEnd.at(18)))
        | (quint32(quint8(seqEnd.at(19))) << 8U)
        | (quint32(quint8(seqEnd.at(20))) << 16U)
        | (quint32(quint8(seqEnd.at(21))) << 24U);
    const qint32 seqEndActualMv = qint32(quint32(quint8(seqEnd.at(18 + 8)))
        | (quint32(quint8(seqEnd.at(18 + 9))) << 8U)
        | (quint32(quint8(seqEnd.at(18 + 10))) << 16U)
        | (quint32(quint8(seqEnd.at(18 + 11))) << 24U));
    return expect(seqEnd.size() == 18 + 12 + 2
                      && quint8(seqEnd.at(2)) == 0x27U
                      && quint8(seqEnd.at(18 + 4)) == 0U
                      && seqEndTaskId == 0x7007U
                      && seqEndActualMv == -123,
                  QStringLiteral("STEP_SEQUENCE_END 帧"));
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication application(argc, argv);
    if (!testStartTestAck()
        || !testValidationAck()
        || !testPlanEncoding()
        || !testBadFrameCrcRejected()
        || !testMetricResult()
        || !testHoldRangeMetricResult()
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
