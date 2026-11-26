/**
 * @file RelayTestCommandService.cpp
 * @brief 三模式继电器测试命令下发服务实现。
 *
 * 本文件负责将业务层“开始试验”及模式编码为BACP帧，
 * 并通过 DeviceConnectionService 按槽位路由下发到嵌入式客户端。
 * 命令写入TCP后保存待确认上下文；只有收到与工位、任务号、模式和序号均
 * 匹配的START_TEST_ACK，才通知工作台进入“任务执行中”。应答超时或MCU
 * 拒绝时，本服务统一向界面返回可读的失败原因。
 *
 * Author : LiangJie
 * Created: 2026-08-08
 */
#include "RelayTestCommandService.h"

#include "comm/DeviceConnectionService.h"
#include "protocol/BacpRelayTestCodec.h"
#include "protocol/BacpRelayTestPlanCodec.h"
#include <QTimer>

namespace {
constexpr int kValidationTimeoutMs = 3000;   ///< 一条启动链允许等待综合校验的总时间。
constexpr int kHardwareRetryDelayMs = 500;  ///< AMC首帧未就绪后的重试间隔。
constexpr quint8 kHardwareRetryLimit = 5U;  ///< 3秒总窗口内最多重试5次。
constexpr quint32 kCoilSnapshotNotReady = 0x00000002U; ///< AMC快照未就绪详情码。
}

RelayTestCommandService::RelayTestCommandService(DeviceConnectionService *connection,
                                                 QObject *parent)
    : QObject(parent),
      m_connection(connection)
{
    if (m_connection != nullptr) {
        connect(m_connection, &DeviceConnectionService::rawDataReceived,
                this, &RelayTestCommandService::onRawDataReceived);
    }
}

/**
 * @brief 向指定槽位嵌入式客户端下发三模式共用START_TEST命令。
 * @param slot      目标槽位（0基，0..7），对应板卡ID=slot+1。
 * @param taskId    上位机分配的任务流水号（>0，全局递增）。
 * @param[out] errorText 失败时写入可读原因（可为nullptr忽略）。
 * @return 帧编码成功、写入TCP发送缓冲区并进入等待ACK状态则返回 true。
 *
 * 本方法对应整条启动链路的下发步骤07～10。
 */
bool RelayTestCommandService::startTest(int slot,
                                        quint32 taskId,
                                        quint8 testMode,
                                        const RelayTestProfile &profile,
                                        QString *errorText)
{
    emit commandLogGenerated(
        slot, taskId,
        QStringLiteral("[启动01] 开始协议启动链：模式=%1").arg(testMode));

    /* [任务步骤07] 校验目标客户端在线，并禁止同一工位并发等待两条开始应答。 */
    if (m_connection == nullptr || !m_connection->isConnected(slot)) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("当前工位的嵌入式客户端未连接");
        return false;
    }
    if (m_pendingStarts.contains(slot) || m_pendingValidations.contains(slot)) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("当前工位正在等待下位机确认上一条开始命令");
        return false;
    }

    /* [任务步骤08] 将数据库型号、案例参数和指标阈值编码为配置快照。 */
    BacpRelayTestCodec::TestConfig config;
    config.taskId = taskId;
    config.testMode = testMode;
    config.contactGroups = quint8(profile.contactGroups);
    config.templateId = quint32(profile.templateId);
    config.testCaseId = quint32(profile.testCaseId);
    config.enabledMetricMask = profile.enabledMetricMask;
    config.requiredMetricMask = profile.requiredMetricMask;
    config.startVoltageMv = profile.caseRule.startVoltageMv;
    config.maxVoltageMv = profile.caseRule.maxVoltageMv;
    config.stepVoltageMv = profile.caseRule.stepVoltageMv;
    config.ratedVoltageMv = profile.caseRule.ratedVoltageMv;
    config.currentLimitUa = profile.caseRule.currentLimitUa;
    config.stableTimeMs = profile.caseRule.stableTimeMs;
    config.cycleDelayMs = profile.caseRule.cycleDelayMs;
    config.energizeTimeMs = profile.caseRule.energizeTimeMs;
    config.deenergizeTimeMs = profile.caseRule.deenergizeTimeMs;
    config.actionTimeoutMs = profile.caseRule.actionTimeoutMs;
    config.cycleCount = profile.caseRule.cycleCount;

    /* 指标规则只保存在Qt任务快照中；MCU不接收阈值，也不执行PASS/FAIL判定。 */

    quint32 configCrc32 = 0U;
    const QByteArray configFrame = BacpRelayTestCodec::buildTestConfig(
        config, ++m_sequence, &configCrc32);
    if (configFrame.isEmpty()) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("测试配置编码失败");
        emit commandLogGenerated(slot, taskId,
                                 QStringLiteral("[启动02] 配置编码失败"));
        return false;
    }
    if (!m_connection->sendRawData(slot, configFrame)) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("测试配置未能下发到嵌入式客户端");
        emit commandLogGenerated(slot, taskId,
                                 QStringLiteral("[启动02] 配置发送失败"));
        return false;
    }
    emit commandLogGenerated(
        slot, taskId,
        QStringLiteral("[启动02] 配置已发送：%1字节，CRC32=0x%2")
            .arg(configFrame.size())
            .arg(configCrc32, 8, 16, QLatin1Char('0')));

    /* [任务步骤09] 将XML白名单流程编译为定长步骤计划，不发送XML原文。 */
    quint32 planCrc32 = 0U;
    const QByteArray planFrame = BacpRelayTestPlanCodec::buildSetTestPlan(
        taskId, profile, ++m_sequence, &planCrc32, errorText);
    if (planFrame.isEmpty()) {
        emit commandLogGenerated(
            slot, taskId,
            QStringLiteral("[启动03] 计划编译失败：%1")
                .arg(errorText != nullptr ? *errorText
                                          : QStringLiteral("未知原因")));
        return false;
    }
    if (!m_connection->sendRawData(slot, planFrame)) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("测试计划未能下发到嵌入式客户端");
        emit commandLogGenerated(slot, taskId,
                                 QStringLiteral("[启动03] 计划发送失败"));
        return false;
    }
    emit commandLogGenerated(
        slot, taskId,
        QStringLiteral("[启动03] 计划已发送：%1步，%2字节，CRC32=0x%3")
            .arg(profile.workflow.steps.size())
            .arg(planFrame.size())
            .arg(planCrc32, 8, 16, QLatin1Char('0')));

    /* [任务步骤10] 请求MCU一次性校验配置、计划、硬件能力和安全输出状态。 */
    const quint8 validationSequence = ++m_sequence;
    const QByteArray validationFrame = BacpRelayTestCodec::buildValidateConfig(
        taskId, configCrc32, validationSequence);
    if (validationFrame.isEmpty()) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("综合校验命令编码失败");
        emit commandLogGenerated(slot, taskId,
                                 QStringLiteral("[启动04] 综合校验编码失败"));
        return false;
    }

    /* 先登记等待上下文再写入TCP，避免极快应答早于上下文建立。 */
    m_pendingValidations.insert(
        slot, PendingValidation{taskId, configCrc32, testMode,
                                validationSequence, 0U});
    if (!m_connection->sendRawData(slot, validationFrame)) {
        m_pendingValidations.remove(slot);
        if (errorText != nullptr)
            *errorText = QStringLiteral("综合校验命令未能下发到嵌入式客户端");
        emit commandLogGenerated(slot, taskId,
                                 QStringLiteral("[启动04] 综合校验发送失败"));
        return false;
    }
    emit commandLogGenerated(
        slot, taskId,
        QStringLiteral("[启动04] 综合校验已发送，等待MCU应答：序号=%1")
            .arg(validationSequence));
    QTimer::singleShot(kValidationTimeoutMs, this, [this, slot, taskId]() {
        const auto it = m_pendingValidations.constFind(slot);
        if (it == m_pendingValidations.cend()
            || it->taskId != taskId) {
            return;
        }
        m_pendingValidations.remove(slot);
        emit commandLogGenerated(
            slot, taskId,
            QStringLiteral("[启动05] 综合校验总等待超时（3000ms）"));
        emit testStartRejected(slot, taskId, 0xFFU,
                               QStringLiteral("下位机综合校验应答超时"));
    });
    return true;
}

/**
 * @brief 在原配置和计划快照不变的前提下重新发送VALIDATE_CONFIG。
 * @param slot 零基卡槽号。
 * @param taskId 当前启动链任务号，用于过滤超时后到达的延迟回调。
 */
void RelayTestCommandService::retryValidation(int slot, quint32 taskId)
{
    auto pending = m_pendingValidations.find(slot);
    if (pending == m_pendingValidations.end() || pending->taskId != taskId
        || pending->sequence != 0U) {
        return;
    }

    const quint8 sequence = ++m_sequence;
    const QByteArray frame = BacpRelayTestCodec::buildValidateConfig(
        pending->taskId, pending->configCrc32, sequence);
    /* 与首次下发一致，先登记新序号，避免极快应答早于上下文更新。 */
    pending->sequence = sequence;
    if (frame.isEmpty() || m_connection == nullptr
        || !m_connection->sendRawData(slot, frame)) {
        m_pendingValidations.erase(pending);
        emit commandLogGenerated(
            slot, taskId,
            QStringLiteral("[启动05] AMC快照就绪重试发送失败"));
        emit testStartRejected(slot, taskId, 0xFFU,
                               QStringLiteral("综合校验重试发送失败"));
        return;
    }

    emit commandLogGenerated(
        slot, taskId,
        QStringLiteral("[启动05] 已重新请求综合校验：序号=%1，重试=%2/%3")
            .arg(sequence).arg(pending->retryCount).arg(kHardwareRetryLimit));
}

bool RelayTestCommandService::sendStartAfterValidation(
    int slot,
    const PendingValidation &validation,
    QString *errorText)
{
    const quint8 sequence = ++m_sequence;
    const QByteArray frame = BacpRelayTestCodec::buildStartTest(
        validation.taskId, validation.testMode, validation.configCrc32, sequence);
    if (frame.isEmpty()) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("开始任务命令编码失败");
        return false;
    }

    /* 与综合校验相同，先登记上下文再发送，保证极快应答也能正确匹配。 */
    m_pendingStarts.insert(
        slot, PendingStart{validation.taskId, validation.testMode, sequence});
    if (!m_connection->sendRawData(slot, frame)) {
        m_pendingStarts.remove(slot);
        if (errorText != nullptr)
            *errorText = QStringLiteral("开始任务命令未能写入TCP连接");
        return false;
    }
    emit commandLogGenerated(
        slot, validation.taskId,
        QStringLiteral("[启动06] START_TEST已发送，等待MCU接受：序号=%1")
            .arg(sequence));
    QTimer::singleShot(3000, this,
                       [this, slot, taskId = validation.taskId, sequence]() {
        const auto it = m_pendingStarts.constFind(slot);
        if (it == m_pendingStarts.cend()
            || it->taskId != taskId || it->sequence != sequence) {
            return;
        }
        m_pendingStarts.remove(slot);
        emit commandLogGenerated(
            slot, taskId,
            QStringLiteral("[启动06] START_TEST应答超时（3000ms）"));
        emit testStartRejected(slot, taskId, 0xFFU,
                               QStringLiteral("下位机开始任务应答超时"));
    });
    return true;
}

bool RelayTestCommandService::sendPowerApplied(int slot,
                                               quint32 taskId,
                                               quint32 requestId,
                                               qint32 targetVoltageMv,
                                               qint32 actualVoltageMv,
                                               quint8 applied,
                                               QString *errorText)
{
    if (m_connection == nullptr || !m_connection->isConnected(slot)) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("当前工位的嵌入式客户端未连接");
        return false;
    }
    const QByteArray frame = BacpRelayTestCodec::buildPowerApplied(
        taskId, requestId, targetVoltageMv, actualVoltageMv, applied,
        ++m_sequence);
    if (frame.isEmpty()) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("POWER_APPLIED 编码失败");
        return false;
    }
    if (!m_connection->sendRawData(slot, frame)) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("POWER_APPLIED 发送失败");
        return false;
    }
    return true;
}

bool RelayTestCommandService::sendStepSequenceEnd(int slot,
                                                   quint32 taskId,
                                                   qint32 lastActualMv,
                                                   QString *errorText)
{
    if (m_connection == nullptr || !m_connection->isConnected(slot)) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("当前工位的嵌入式客户端未连接");
        return false;
    }
    const QByteArray frame = BacpRelayTestCodec::buildStepSequenceEnd(
        taskId, 0U, lastActualMv, ++m_sequence);
    if (frame.isEmpty()) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("STEP_SEQUENCE_END 编码失败");
        return false;
    }
    if (!m_connection->sendRawData(slot, frame)) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("STEP_SEQUENCE_END 发送失败");
        return false;
    }
    return true;
}

bool RelayTestCommandService::stopTest(int slot,
                                       quint32 taskId,
                                       quint8 reason,
                                       QString *errorText)
{
    // 停止必须撤销尚未完成的启动链，避免综合校验重试在停止之后又发START。
    const auto validation = m_pendingValidations.constFind(slot);
    if (validation != m_pendingValidations.cend() && validation->taskId == taskId)
        m_pendingValidations.remove(slot);
    const auto start = m_pendingStarts.constFind(slot);
    if (start != m_pendingStarts.cend() && start->taskId == taskId)
        m_pendingStarts.remove(slot);
    if (m_connection == nullptr || !m_connection->isConnected(slot)
        || taskId == 0U || reason < 1U || reason > 5U) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("停止命令的连接、任务号或原因无效");
        return false;
    }
    const QByteArray frame = BacpRelayTestCodec::buildStopTest(
        taskId, reason, ++m_sequence);
    if (frame.isEmpty() || !m_connection->sendRawData(slot, frame)) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("停止命令发送失败");
        return false;
    }
    return true;
}

bool RelayTestCommandService::requestTestStatus(int slot,
                                                quint32 taskId,
                                                QString *errorText)
{
    if (m_connection == nullptr || !m_connection->isConnected(slot)) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("当前工位的嵌入式客户端未连接");
        return false;
    }
    const QByteArray frame = BacpRelayTestCodec::buildGetTestStatus(
        taskId, ++m_sequence);
    if (frame.isEmpty() || !m_connection->sendRawData(slot, frame)) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("任务状态查询发送失败");
        return false;
    }
    return true;
}

void RelayTestCommandService::onRawDataReceived(int slot, const QByteArray &data)
{
    /* [任务步骤11] 接收指定工位字节流，并从粘包/拆包数据中提取开始应答。 */
    if (slot < 0 || data.isEmpty())
        return;

    const BacpRelayTestCodec::DecodedFrames decoded = m_ackCodecs[slot].process(data);
    for (const BacpRelayTestCodec::ValidationAck &ack : decoded.validationAcks) {
        auto pending = m_pendingValidations.find(slot);
        if (pending == m_pendingValidations.end()
            || pending->taskId != ack.taskId
            || pending->configCrc32 != ack.configCrc32
            || pending->sequence != ack.sequence) {
            continue;
        }
        const PendingValidation validation = pending.value();
        if (!ack.accepted()) {
            /* AMC刚启动但首帧尚未形成时保持校验状态，500ms后在总超时内重试。 */
            if (ack.errorCode == 6U && ack.detail == kCoilSnapshotNotReady
                && pending->retryCount < kHardwareRetryLimit) {
                pending->retryCount++;
                pending->sequence = 0U;
                emit commandLogGenerated(
                    slot, ack.taskId,
                    QStringLiteral("[启动05] AMC测量快照未就绪，%1ms后自动重试（%2/%3）")
                        .arg(kHardwareRetryDelayMs)
                        .arg(pending->retryCount)
                        .arg(kHardwareRetryLimit));
                QTimer::singleShot(kHardwareRetryDelayMs, this,
                                   [this, slot, taskId = ack.taskId]() {
                    retryValidation(slot, taskId);
                });
                continue;
            }
            m_pendingValidations.remove(slot);
            emit commandLogGenerated(
                slot, ack.taskId,
                QStringLiteral("[启动05] 综合校验未通过：%1")
                    .arg(validationErrorText(ack.errorCode, ack.detail)));
            emit testStartRejected(slot, ack.taskId, ack.result,
                                   validationErrorText(ack.errorCode, ack.detail));
            continue;
        }
        m_pendingValidations.remove(slot);
        emit commandLogGenerated(
            slot, ack.taskId,
            QStringLiteral("[启动05] 综合校验通过：配置CRC32=0x%1")
                .arg(ack.configCrc32, 8, 16, QLatin1Char('0')));
        QString errorText;
        if (!sendStartAfterValidation(slot, validation, &errorText)) {
            emit commandLogGenerated(
                slot, ack.taskId,
                QStringLiteral("[启动06] START_TEST发送失败：%1").arg(errorText));
            emit testStartRejected(slot, ack.taskId, 0xFFU, errorText);
        }
    }
    for (const BacpRelayTestCodec::StartTestAck &ack : decoded.acknowledgements) {
        /* [任务步骤12] 校验工位、任务号、模式和帧序号，过滤无关或过期应答。 */
        const auto pending = m_pendingStarts.constFind(slot);
        if (pending == m_pendingStarts.cend()
            || pending->taskId != ack.taskId
            || pending->testMode != ack.testMode
            || pending->sequence != ack.sequence) {
            continue;
        }

        m_pendingStarts.remove(slot);
        /* [任务步骤13] 将MCU接受/拒绝结果转换为业务信号，交回MainWindow和工作台。 */
        if (ack.accepted()) {
            emit commandLogGenerated(
                slot, ack.taskId,
                QStringLiteral("[启动07] MCU已接受任务，模式=%1").arg(ack.testMode));
            emit testStartAccepted(slot, ack.taskId, ack.testMode);
        } else {
            emit commandLogGenerated(
                slot, ack.taskId,
                QStringLiteral("[启动07] MCU拒绝任务：%1")
                    .arg(submitResultText(ack.result)));
            emit testStartRejected(slot, ack.taskId, ack.result,
                                   submitResultText(ack.result));
        }
    }
    /* 先处理ACK以建立数据库子任务，再交付同一TCP包内可能紧随其后的指标。 */
    for (const BacpRelayTestCodec::MetricResult &result : decoded.metricResults)
        emit metricResultReceived(slot, result);
    for (const BacpRelayTestCodec::StateChanged &state : decoded.stateChanges)
        emit stateChangedReceived(slot, state);
    for (const BacpRelayTestCodec::TestFinished &finished : decoded.testFinished)
        emit testFinishedReceived(slot, finished);
    for (const BacpRelayTestCodec::PowerRequest &request : decoded.powerRequests)
        emit powerRequestReceived(slot, request);
    for (const BacpRelayTestCodec::FaultEvent &fault : decoded.faultEvents)
        emit faultEventReceived(slot, fault);
}

QString RelayTestCommandService::submitResultText(quint8 result)
{
    switch (result) {
    case 2U: return QStringLiteral("开始任务参数错误");
    case 3U: return QStringLiteral("下位机试验任务尚未就绪");
    case 4U: return QStringLiteral("下位机已有任务正在运行");
    case 5U: return QStringLiteral("下位机不支持当前配置CRC");
    case 6U: return QStringLiteral("下位机试验任务队列已满");
    default: return QStringLiteral("下位机拒绝开始任务");
    }
}

QString RelayTestCommandService::validationErrorText(quint16 errorCode,
                                                     quint32 detail)
{
    QString reason;
    switch (errorCode) {
    case 1U: reason = QStringLiteral("配置快照缺失"); break;
    case 2U: reason = QStringLiteral("配置CRC不匹配"); break;
    case 3U: reason = QStringLiteral("测试计划缺失"); break;
    case 4U: reason = QStringLiteral("测试计划格式或CRC错误"); break;
    case 5U: reason = QStringLiteral("任务号或测试模式不匹配"); break;
    case 6U:
        if (detail == 0x00000001U) {
            reason = QStringLiteral("继电器试验任务队列尚未就绪");
        } else if (detail == 0x00000002U) {
            reason = QStringLiteral("AMC131M02尚未产生有效线圈测量快照");
        } else if ((detail & 0xFFFF0000U) == 0x00010000U) {
            const qint16 captureStatus = qint16(detail & 0xFFFFU);
            reason = QStringLiteral("比较器边沿捕获初始化失败（驱动状态=%1）")
                         .arg(captureStatus);
        } else {
            reason = QStringLiteral("采集或比较器硬件尚未就绪");
        }
        break;
    case 7U: reason = QStringLiteral("K0或NMOS未处于安全断开状态"); break;
    case 8U: reason = QStringLiteral("下位机已有任务正在执行"); break;
    default: reason = QStringLiteral("未知综合校验错误"); break;
    }
    return QStringLiteral("%1（错误码=%2，详情=0x%3）")
        .arg(reason).arg(errorCode).arg(detail, 8, 16, QLatin1Char('0'));
}
