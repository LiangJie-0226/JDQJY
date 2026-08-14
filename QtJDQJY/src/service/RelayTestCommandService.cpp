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
#include <QTimer>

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
    /* [任务步骤07] 校验目标客户端在线，并禁止同一工位并发等待两条开始应答。 */
    if (m_connection == nullptr || !m_connection->isConnected(slot)) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("当前工位的嵌入式客户端未连接");
        return false;
    }
    if (m_pendingStarts.contains(slot)) {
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
    config.holdTimeMs = profile.caseRule.holdTimeMs;
    config.energizeTimeMs = profile.caseRule.energizeTimeMs;
    config.deenergizeTimeMs = profile.caseRule.deenergizeTimeMs;
    config.actionTimeoutMs = profile.caseRule.actionTimeoutMs;
    config.cycleCount = profile.caseRule.cycleCount;

    /* 指标规则只保存在Qt任务快照中；MCU不接收阈值，也不执行PASS/FAIL判定。 */

    quint32 configCrc32 = 0U;
    const QByteArray configFrame = BacpRelayTestCodec::buildTestConfig(
        config, ++m_sequence, &configCrc32);
    if (configFrame.isEmpty() || !m_connection->sendRawData(slot, configFrame)) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("测试配置未能下发到嵌入式客户端");
        return false;
    }

    /* [任务步骤09] 使用同一配置CRC编码START_TEST，防止错用旧阈值。 */
    const quint8 sequence = ++m_sequence;
    const QByteArray frame = BacpRelayTestCodec::buildStartTest(
        taskId, testMode, configCrc32, sequence);
    if (frame.isEmpty()) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("开始任务命令BACP编码失败");
        return false;
    }

    /* [任务步骤10] 按工位路由到对应TCP套接字，并写入发送缓冲区。 */
    if (!m_connection->sendRawData(slot, frame)) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("开始任务命令未能写入TCP连接");
        return false;
    }

    /* [任务步骤11] 保存待确认上下文，并启动3秒START_TEST_ACK超时保护。 */
    m_pendingStarts.insert(slot, PendingStart{taskId, testMode, sequence});
    QTimer::singleShot(3000, this, [this, slot, taskId, sequence]() {
        const auto it = m_pendingStarts.constFind(slot);
        if (it == m_pendingStarts.cend()
            || it->taskId != taskId || it->sequence != sequence) {
            return;
        }
        m_pendingStarts.remove(slot);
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

void RelayTestCommandService::onRawDataReceived(int slot, const QByteArray &data)
{
    /* [任务步骤11] 接收指定工位字节流，并从粘包/拆包数据中提取开始应答。 */
    if (slot < 0 || data.isEmpty())
        return;

    const BacpRelayTestCodec::DecodedFrames decoded = m_ackCodecs[slot].process(data);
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
            emit testStartAccepted(slot, ack.taskId, ack.testMode);
        } else {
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
