/**
 * @file BacpRelayTestPlanCodec.cpp
 * @brief SET_TEST_PLAN白名单动作、参数和CRC编码实现。
 */
#include "BacpRelayTestPlanCodec.h"

#include <QHash>

namespace {
constexpr quint8 kMagic = 0xBAU;
constexpr quint8 kVersion = 0x01U;
constexpr quint8 kSetTestPlan = 0x26U;
constexpr quint8 kGlobalChannel = 0xFFU;
constexpr qsizetype kBacpHeaderSize = 18;
constexpr qsizetype kBacpCrcSize = 2;
constexpr qsizetype kPlanHeaderSize = 12;
constexpr qsizetype kPlanStepSize = 16;
constexpr qsizetype kPlanCrcSize = 4;
constexpr qsizetype kMaximumStepCount = 32;
constexpr qint32 kHoldFormulaLastStable = 2;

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

quint8 actionCode(const QString &code)
{
    static const QHash<QString, quint8> actions = {
        {QStringLiteral("SAFE_CHECK"), 1U},
        {QStringLiteral("SET_POWER"), 2U},
        {QStringLiteral("ARM_ACQUISITION"), 3U},
        {QStringLiteral("SET_K0"), 4U},
        {QStringLiteral("SET_NMOS"), 5U},
        {QStringLiteral("MEASURE_METRICS"), 6U},
        {QStringLiteral("LOOP_STEP_VOLTAGE"), 7U},
        {QStringLiteral("CAPTURE_PICKUP_VOLTAGE"), 8U},
        {QStringLiteral("CAPTURE_RELEASE_VOLTAGE"), 9U},
        {QStringLiteral("CALCULATE_HOLD_VOLTAGE"), 10U},
        {QStringLiteral("MEASURE_PICKUP"), 11U},
        {QStringLiteral("MEASURE_RELEASE"), 12U},
        {QStringLiteral("SAFE_FINISH"), 13U}
    };
    return actions.value(code.trimmed().toUpper(), 0U);
}

quint8 ownerCode(const QString &owner)
{
    const QString normalized = owner.trimmed().toUpper();
    if (normalized == QStringLiteral("QT"))
        return 1U;
    if (normalized == QStringLiteral("MCU"))
        return 2U;
    if (normalized == QStringLiteral("QT+MCU")
        || normalized == QStringLiteral("MCU+QT")) {
        return 3U;
    }
    return 0U;
}

qint32 voltageValue(const RelayCaseRule &rule, const QString &source, bool *ok)
{
    const QString name = source.trimmed();
    if (name == QStringLiteral("startVoltageMv")) {
        *ok = true;
        return rule.startVoltageMv;
    }
    if (name == QStringLiteral("maxVoltageMv")) {
        *ok = true;
        return rule.maxVoltageMv;
    }
    if (name == QStringLiteral("stepVoltageMv")) {
        *ok = true;
        return rule.stepVoltageMv;
    }
    if (name == QStringLiteral("ratedVoltageMv")) {
        *ok = true;
        return rule.ratedVoltageMv;
    }
    *ok = false;
    return 0;
}

bool stepArguments(const RelayWorkflowStep &step,
                   const RelayCaseRule &rule,
                   qint32 *argument0,
                   qint32 *argument1)
{
    *argument0 = 0;
    *argument1 = 0;
    const QString code = step.code.trimmed().toUpper();
    if (code == QStringLiteral("SET_POWER")) {
        bool ok = false;
        QString source = step.parameters.value(QStringLiteral("voltageSource"));
        if (source.isEmpty())
            source = step.parameters.value(QStringLiteral("targetSource"));
        *argument0 = voltageValue(rule, source, &ok);
        return ok;
    }
    if (code == QStringLiteral("LOOP_STEP_VOLTAGE")) {
        bool startOk = false;
        bool stepOk = false;
        *argument0 = voltageValue(rule, step.parameters.value(QStringLiteral("startSource")), &startOk);
        *argument1 = voltageValue(rule, step.parameters.value(QStringLiteral("stepSource")), &stepOk);
        return startOk && stepOk && *argument1 > 0;
    }
    if (code == QStringLiteral("CALCULATE_HOLD_VOLTAGE")) {
        if (step.parameters.value(QStringLiteral("formula"))
            != QStringLiteral("lastStableBeforeRelease")) {
            return false;
        }
        *argument0 = kHoldFormulaLastStable;
    } else if (code == QStringLiteral("SET_K0")
               || code == QStringLiteral("SET_NMOS")) {
        *argument0 = step.state;
    }
    return true;
}
}

QByteArray BacpRelayTestPlanCodec::buildSetTestPlan(
    quint32 taskId,
    const RelayTestProfile &profile,
    quint8 sequence,
    quint32 *planCrc32,
    QString *errorText)
{
    const bool appendSafetyStep = profile.workflow.steps.isEmpty()
        || profile.workflow.steps.constLast().code.trimmed().toUpper()
               != QStringLiteral("SAFE_FINISH");
    const qsizetype sourceStepCount = profile.workflow.steps.size();
    const qsizetype stepCount = sourceStepCount + (appendSafetyStep ? 1 : 0);
    if (taskId == 0U || stepCount < 1 || stepCount > kMaximumStepCount) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("测试计划任务号或步骤数量无效");
        return {};
    }

    QByteArray payload(kPlanHeaderSize + stepCount * kPlanStepSize + kPlanCrcSize,
                       char(0));
    writeLe32(payload, 0, taskId);
    writeLe16(payload, 4, 1U);
    payload[6] = char(stepCount);
    payload[7] = char(1U);
    payload[8] = char(profile.workflow.hasCycle ? profile.workflow.cycleFirstOrder : 0);
    payload[9] = char(profile.workflow.hasCycle ? profile.workflow.cycleLastOrder : 0);
    writeLe16(payload, 10, profile.workflow.hasCycle
                            ? profile.caseRule.cycleCount : quint16(1U));

    for (qsizetype index = 0; index < sourceStepCount; ++index) {
        const RelayWorkflowStep &step = profile.workflow.steps.at(index);
        const quint8 action = actionCode(step.code);
        const quint8 owner = ownerCode(step.owner);
        if (step.order != index + 1 || action == 0U || owner == 0U) {
            if (errorText != nullptr)
                *errorText = QStringLiteral("测试计划步骤%1的顺序、动作或执行方无效")
                                 .arg(index + 1);
            return {};
        }
        qint32 argument0 = 0;
        qint32 argument1 = 0;
        if (!stepArguments(step, profile.caseRule, &argument0, &argument1)) {
            if (errorText != nullptr)
                *errorText = QStringLiteral("测试计划步骤%1的动作参数无效").arg(step.order);
            return {};
        }
        const qsizetype offset = kPlanHeaderSize + index * kPlanStepSize;
        payload[offset] = char(step.order);
        payload[offset + 1] = char(action);
        payload[offset + 2] = char(owner);
        quint8 flags = step.inCycle ? 0x01U : 0U;
        if (step.state == 0 || step.state == 1)
            flags |= 0x02U;
        payload[offset + 3] = char(flags);
        payload[offset + 4] = char(step.state);
        writeLe32(payload, offset + 8, quint32(argument0));
        writeLe32(payload, offset + 12, quint32(argument1));
    }

    /* SafetyFinalize已通过XML白名单校验；若Workflow未显式列出，则编译为末尾安全步骤。 */
    if (appendSafetyStep) {
        const qsizetype offset = kPlanHeaderSize + sourceStepCount * kPlanStepSize;
        payload[offset] = char(sourceStepCount + 1);
        payload[offset + 1] = char(actionCode(QStringLiteral("SAFE_FINISH")));
        payload[offset + 2] = char(ownerCode(QStringLiteral("Qt+MCU")));
    }

    const quint32 checksum32 = crc32(payload.first(payload.size() - kPlanCrcSize));
    writeLe32(payload, payload.size() - kPlanCrcSize, checksum32);
    if (planCrc32 != nullptr)
        *planCrc32 = checksum32;

    QByteArray frame(kBacpHeaderSize + payload.size() + kBacpCrcSize, char(0));
    frame[0] = char(kMagic);
    frame[1] = char(kVersion);
    frame[2] = char(kSetTestPlan);
    frame[5] = char(kGlobalChannel);
    frame[7] = char(sequence);
    frame[8] = char(static_cast<quint8>(profile.caseRule.mode));
    writeLe16(frame, 16, quint16(payload.size()));
    frame.replace(kBacpHeaderSize, payload.size(), payload);
    writeLe16(frame, frame.size() - kBacpCrcSize,
              crc16(frame.first(frame.size() - kBacpCrcSize)));
    return frame;
}
