/**
 * @file RelayTestWorkflowService.cpp
 * @brief 继电器试验启动流程编排服务实现。
 */
#include "RelayTestWorkflowService.h"

#include "comm/DeviceConnectionService.h"
#include "model/CalibTask.h"
#include "model/MeasureRecord.h"
#include "model/SubTask.h"
#include "persist/Database.h"
#include "persist/Repository/CalibTaskRepo.h"
#include "persist/Repository/MeasureRecordRepo.h"
#include "MeasurementWriter.h"
#include "TaskRecoveryStore.h"
#include "persist/Repository/SubTaskRepo.h"
#include "persist/Repository/SubTaskMetricRuleRepo.h"
#include "persist/TransactionGuard.h"
#include "service/AuthService.h"
#include "service/PowerSupplyService.h"
#include "service/RelayTestCommandService.h"

#include <QDateTime>
#include <QSet>
#include <QTimer>

#include <utility>

namespace {
/** @brief 将BACP指标位转换为现场可读名称。 */
QString metricName(quint8 itemBit)
{
    static const char *const names[] = {
        "线圈功率", "线圈阻抗", "吸合电压", "保持电压",
        "释放电压", "接触电阻", "吸合时间", "释放时间",
        "吸合回跳时间", "吸合断开时间", "释放断开时间", "释放回跳时间"
    };
    return itemBit < 12U ? QString::fromUtf8(names[itemBit])
                         : QStringLiteral("未知指标bit%1").arg(itemBit);
}

/** @brief 将线路定点值转换为便于联调核对的物理量文本。 */
QString metricValueText(qint32 value, quint8 unit)
{
    switch (unit) {
    case 1U: return QStringLiteral("%1 mV").arg(double(value) / 1000.0, 0, 'f', 3);
    case 2U: return QStringLiteral("%1 mA").arg(double(value) / 1000.0, 0, 'f', 3);
    case 3U: return QStringLiteral("%1 mΩ").arg(value);
    case 6U: return QStringLiteral("%1 mΩ").arg(double(value) / 1000.0, 0, 'f', 3);
    case 4U: return QStringLiteral("%1 mW").arg(value);
    case 5U: return QStringLiteral("%1 ms").arg(double(value) / 1000.0, 0, 'f', 3);
    default: return QStringLiteral("%1（未知单位%2）").arg(value).arg(unit);
    }
}

/** @brief 把MCU定点数转换到数据库规则声明的工程单位。 */
bool convertMetricValue(qint32 wireValue,
                        quint8 wireUnit,
                        const QString &targetUnit,
                        double *value)
{
    if (value == nullptr)
        return false;
    if (wireUnit == 1U && targetUnit.compare(QStringLiteral("V"), Qt::CaseInsensitive) == 0)
        *value = double(wireValue) / 1000000.0;
    else if (wireUnit == 1U && targetUnit.compare(QStringLiteral("mV"), Qt::CaseInsensitive) == 0)
        *value = double(wireValue) / 1000.0;
    else if (wireUnit == 2U && targetUnit.compare(QStringLiteral("A"), Qt::CaseInsensitive) == 0)
        *value = double(wireValue) / 1000000.0;
    else if (wireUnit == 2U && targetUnit.compare(QStringLiteral("mA"), Qt::CaseInsensitive) == 0)
        *value = double(wireValue) / 1000.0;
    else if (wireUnit == 6U && targetUnit.compare(QStringLiteral("mΩ"), Qt::CaseInsensitive) == 0)
        *value = double(wireValue) / 1000.0;
    else if (wireUnit == 6U && targetUnit.compare(QStringLiteral("Ω"), Qt::CaseInsensitive) == 0)
        *value = double(wireValue) / 1000000.0;
    else if (wireUnit == 3U && targetUnit.compare(QStringLiteral("mΩ"), Qt::CaseInsensitive) == 0)
        *value = double(wireValue);
    else if (wireUnit == 3U && targetUnit.compare(QStringLiteral("Ω"), Qt::CaseInsensitive) == 0)
        *value = double(wireValue) / 1000.0;
    else if (wireUnit == 4U && targetUnit.compare(QStringLiteral("mW"), Qt::CaseInsensitive) == 0)
        *value = double(wireValue);
    else if (wireUnit == 4U && targetUnit.compare(QStringLiteral("W"), Qt::CaseInsensitive) == 0)
        *value = double(wireValue) / 1000.0;
    else if (wireUnit == 5U && targetUnit.compare(QStringLiteral("ms"), Qt::CaseInsensitive) == 0)
        *value = double(wireValue) / 1000.0;
    else if ((wireUnit == 1U && targetUnit.compare(QStringLiteral("uV"), Qt::CaseInsensitive) == 0)
             || (wireUnit == 2U && targetUnit.compare(QStringLiteral("uA"), Qt::CaseInsensitive) == 0)
             || (wireUnit == 5U && targetUnit.compare(QStringLiteral("us"), Qt::CaseInsensitive) == 0))
        *value = double(wireValue);
    else
        return false;
    return true;
}

/**
 * @brief 将MCU数值通道转换为数据库和界面使用的业务通道。
 *
 * 接触电阻使用NO/NC；时间指标使用G1～G4表示4组触点，0xFF表示ALL全局汇总；
 * 线圈功率、阻抗和电压等天然全局指标保持空通道。
 */
QString resultRuleChannel(const BacpRelayTestCodec::MetricResult &result)
{
    if (result.itemBit == 5U) {
        return (result.channel & 1U) == 0U ? QStringLiteral("NO")
                                          : QStringLiteral("NC");
    }
    if (result.itemBit >= 6U && result.itemBit <= 11U) {
        return result.channel == 0xFFU
                   ? QStringLiteral("ALL")
                   : QStringLiteral("G%1").arg(int(result.channel) + 1);
    }
    return QString();
}

/** @brief 生成写入测量记录和弹框的具体通道名称，保留4组触点身份。 */
QString resultRecordChannel(const BacpRelayTestCodec::MetricResult &result)
{
    if (result.itemBit == 5U) {
        const QString contact = (result.channel & 1U) == 0U
                                    ? QStringLiteral("NO") : QStringLiteral("NC");
        return QStringLiteral("%1%2")
            .arg(contact).arg(int(result.channel / 2U) + 1);
    }
    if (result.itemBit >= 6U && result.itemBit <= 11U) {
        return result.channel == 0xFFU
                   ? QStringLiteral("ALL")
                   : QStringLiteral("G%1").arg(int(result.channel) + 1);
    }
    if (result.itemBit == 3U) {
        /* 保持电压区间双帧：0xFE=低值(释放)、0xFD=高值(吸合)，规则通道为空全匹配。 */
        if (result.channel == 0xFEU)
            return QStringLiteral("LO");
        if (result.channel == 0xFDU)
            return QStringLiteral("HI");
    }
    return QString();
}
}

RelayTestWorkflowService::RelayTestWorkflowService(
    DeviceConnectionService *connection,
    RelayTestCommandService *command,
    const QList<PowerSupplyService *> &powerSupplies,
    QObject *parent)
    : QObject(parent),
      m_connection(connection),
      m_command(command),
      m_powerSupplies(powerSupplies)
{
    /* 使用当前毫秒低32位生成进程内任务号起点，并确保0永不作为任务号。 */
    m_nextTaskId = quint32(QDateTime::currentMSecsSinceEpoch() & 0xFFFFFFFFU);
    if (m_nextTaskId == 0U)
        m_nextTaskId = 1U;

    if (Database::instance()->isOpen()) {
        auto q = Database::instance()->exec("SELECT DISTINCT slot FROM sub_task WHERE result='PENDING' AND protocol_task_id<>0");
        while (q.next()) m_recoverySlots.insert(q.value(0).toInt());
    }

    /* 连接服务仅向本编排器提供在线状态，UI无需处理启动阶段掉线保护。 */
    if (m_connection != nullptr) {
        connect(m_connection, &DeviceConnectionService::connectionStateChanged,
                this, &RelayTestWorkflowService::handleConnectionStateChanged);
    }

    // 公共电源只连接一次；同一次到压事件不能同时推进启动和扫描。
    if (m_powerSupplies.size() == 1 && m_powerSupplies.first()) {
        auto *power = m_powerSupplies.first();
        connect(power, &PowerSupplyService::measuredVoltageChanged, this,
                [this](double voltage) {
            const auto participatingSlots = m_powerSlots;
            for (int slot : participatingSlots) emit measuredVoltageChanged(slot, voltage);
        });
        connect(power, &PowerSupplyService::voltageReady,
                this, &RelayTestWorkflowService::handleSharedVoltageReady);
        connect(power, &PowerSupplyService::preparationFailed,
                this, &RelayTestWorkflowService::failSharedPower);
        connect(power, &PowerSupplyService::logGenerated, this,
                [this](const QString &message) { emit logGenerated(QStringLiteral("共享电源"), message); });
        connect(power, &PowerSupplyService::errorOccurred, this,
                [this](const QString &message) {
            emit errorOccurred(message);
            if (!m_powerSlots.isEmpty()) failSharedPower(message);
        });
    }

    /* BACP命令服务负责协议和应答匹配，本编排器只接收最终业务结果。 */
    if (m_command != nullptr) {
        connect(m_command, &RelayTestCommandService::commandLogGenerated,
                this, [this](int slot, quint32 taskId, const QString &message) {
            emit logGenerated(
                QStringLiteral("卡槽%1任务").arg(slot + 1),
                QStringLiteral("任务=%1 | %2").arg(taskId).arg(message));
        });
        connect(m_command, &RelayTestCommandService::testStartAccepted,
                this, &RelayTestWorkflowService::handleTestStartAccepted);
        connect(m_command, &RelayTestCommandService::testStartRejected,
                this, &RelayTestWorkflowService::handleTestStartRejected);
        /* 指标结果统一写入既有通信日志窗口，UI不解析协议字段。 */
        connect(m_command, &RelayTestCommandService::metricResultReceived,
                this, [this](int slot,
                             const BacpRelayTestCodec::MetricResult &result) {
            const auto active = m_activeTasks.constFind(result.taskId);
            if (active == m_activeTasks.cend() || active->slot != slot) {
                emit logGenerated(QStringLiteral("试验结果"),
                                  QStringLiteral("忽略未关联任务%1的指标").arg(result.taskId));
                return;
            }

            if (m_finishingTasks.contains(result.taskId) || m_storageFailed) return;
            const QString ruleChannel = resultRuleChannel(result);
            const QString recordChannel = resultRecordChannel(result);
            const RelayMetricRule *matchedRule = nullptr;
            for (const RelayMetricRule &rule : active->profile.metrics) {
                if (rule.itemBit == int(result.itemBit)
                    && (rule.channel.isEmpty()
                        || rule.channel.compare(ruleChannel, Qt::CaseInsensitive) == 0)) {
                    matchedRule = &rule;
                    break;
                }
            }
            if (matchedRule == nullptr) {
                emit logGenerated(QStringLiteral("试验结果"),
                                  QStringLiteral("任务%1收到未启用指标bit%2")
                                      .arg(result.taskId).arg(result.itemBit));
                return;
            }

            double engineeringValue = 0.0;
            const bool unitValid = convertMetricValue(
                result.value, result.unit, matchedRule->unit, &engineeringValue);
            const bool measurementValid = result.valid != 0U
                && result.faultFlags == 0U && unitValid;
            /* 有效但未配置上下限的指标视为已取得；配置边界时再执行范围判定。 */
            bool judged = true;
            bool passed = measurementValid;
            if (judged && matchedRule->hasMin && engineeringValue < matchedRule->minValue)
                passed = false;
            if (judged && matchedRule->hasMax && engineeringValue > matchedRule->maxValue)
                passed = false;
            if (!measurementValid) {
                judged = true;
                passed = false;
            }

            MeasureRecord record;
            record.setSubTaskId(active->subTaskId);
            record.setTemplateLinkId(matchedRule->linkId);
            const int cycle = active->roundOffset + qMax(1, int(result.cycleIndex));
            if (cycle > active->profile.caseRule.cycleCount)
                return;
            record.setCycleNo(cycle);
            record.setItemBit(result.itemBit);
            record.setChannel(recordChannel);
            record.setItemName(matchedRule->name);
            record.setUnit(matchedRule->unit);
            if (matchedRule->hasMin)
                record.setMinimum(matchedRule->minValue);
            if (matchedRule->hasMax)
                record.setMaximum(matchedRule->maxValue);
            record.setValue(engineeringValue);
            record.setValid(measurementValid);
            record.setOutcome(judged ? (passed ? TestOutcome::Pass : TestOutcome::Fail)
                                     : TestOutcome::Pending);
            record.setSlot(slot);
            record.setTimestampUs(result.timestampUs);
            record.setFaultFlags(result.faultFlags);
            record.setCreatedAt(QDateTime::currentDateTime());
            ensureMeasurementWriter();
            if (!m_measurementWriter->enqueue(record)) {
                m_storageFailed = true;
                emit errorOccurred(QStringLiteral("测量写入队列已满或失败，结果未被接受；停止本批次，禁止标记为通过"));
                failSharedPower(QStringLiteral("测量持久化无法继续"));
                return;
            }

            if(m_connection && m_measurementWriter->pendingCount()>=2048)
                m_connection->setReceptionPaused(true);

            emit logGenerated(
                QStringLiteral("试验结果"),
                QStringLiteral("工位#%1 任务=%2 轮次=%3 指标=%4 通道=%5 "
                               "值=%6 判定=%7 有效=%8 故障=0x%9")
                    .arg(slot + 1)
                    .arg(result.taskId)
                    .arg(result.cycleIndex)
                    .arg(metricName(result.itemBit))
                    .arg(result.channel)
                    .arg(metricValueText(result.value, result.unit))
                    .arg(judged ? (passed ? QStringLiteral("通过") : QStringLiteral("不通过"))
                                : QStringLiteral("仅记录"))
                    .arg(measurementValid ? QStringLiteral("是") : QStringLiteral("否"))
                    .arg(result.faultFlags, 8, 16, QLatin1Char('0')));
        });

        connect(m_command, &RelayTestCommandService::stateChangedReceived,
                this, &RelayTestWorkflowService::handleStateChanged);
        connect(m_command, &RelayTestCommandService::testFinishedReceived,
                this, &RelayTestWorkflowService::handleTestFinished);
        connect(m_command, &RelayTestCommandService::powerRequestReceived,
                this, &RelayTestWorkflowService::handlePowerRequest);
        connect(m_command, &RelayTestCommandService::faultEventReceived,
                this, &RelayTestWorkflowService::handleFaultEvent);
    }
}

bool RelayTestWorkflowService::startTest(int slot,
                                         const RelayTestProfile &profile)
{
    return startBatch(QList<int>{slot}, QList<RelayTestProfile>{profile});
}

bool RelayTestWorkflowService::startBatch(
    const QList<int> &slotIndices,
    const QList<RelayTestProfile> &profiles,
    const QHash<int, QString> &originalReports)
{
    if (!m_recoverySlots.isEmpty()) {
        for (int slot : slotIndices) emit testStartFailed(slot, QStringLiteral("存在未完成任务，正在等待板卡状态核实，请勿启动新批次"));
        return false;
    }
    if (m_storageFailed || (m_measurementWriter && m_measurementWriter->pendingCount() > 0)) {
        for (int slot : slotIndices)
            emit testStartFailed(slot, QStringLiteral("测量数据正在提交或写入已失败，请先检查持久化状态"));
        return false;
    }
    /* [批次步骤01] 校验批次参数和依赖服务，禁止建立空批次。 */
    if (m_connection == nullptr || m_command == nullptr || (m_powerSupplies.size() != 1 || m_powerSupplies.first() == nullptr)) {
        for (int slot : slotIndices)
            emit testStartFailed(slot, QStringLiteral("试验启动服务尚未完整初始化"));
        return false;
    }
    if (slotIndices.isEmpty() || slotIndices.size() > DeviceConnectionService::kMaxSlots
        || slotIndices.size() != profiles.size()) {
        emit errorOccurred(QStringLiteral("批次卡槽与配置快照数量不一致"));
        return false;
    }

    /* [批次步骤02] 当前产品一次只运行一个共享calib_task批次。 */
    if (!m_pendingPowerItems.isEmpty() || !m_waitingStarts.isEmpty()
        || !m_activeTasks.isEmpty()) {
        for (int slot : slotIndices)
            emit testStartFailed(slot, QStringLiteral("已有实验批次正在准备或执行"));
        return false;
    }

    // 电压与时序冲突必须在建库和上电之前拒绝，不能让后到请求覆盖先到目标。
    for (const auto &profile : profiles) {
        if (profile.caseRule.mode != profiles.first().caseRule.mode) {
            for (int slot : slotIndices)
                emit testStartFailed(slot, QStringLiteral("同一批次的所有工位须选择相同试验类型"));
            return false;
        }
        if (!compatibleProfiles(profiles.first(), profile)) {
            for (int slot : slotIndices)
                emit testStartFailed(slot, QStringLiteral("共享电源批次须使用相同模式、电压、时序和执行计划"));
            return false;
        }
    }

    /* [批次步骤03] 校验每个卡槽、配置和公共程控电源。 */
    QList<int> uniqueSlots;
    for (qsizetype index = 0; index < slotIndices.size(); ++index) {
        const int slot = slotIndices.at(index);
        const RelayTestProfile &profile = profiles.at(index);
        const qint32 targetMv = profile.caseRule.mode == RelayCaseRule::Mode::StepUp
            ? profile.caseRule.startVoltageMv : profile.caseRule.ratedVoltageMv;
        QString reason;
        if (slot < 0 || slot >= DeviceConnectionService::kMaxSlots || uniqueSlots.contains(slot))
            reason = QStringLiteral("批次包含无效或重复卡槽");
        else if (!m_connection->isConnected(slot))
            reason = QStringLiteral("当前工位未连接，无法开始任务");
        else if (!profile.isValid())
            reason = QStringLiteral("型号、案例或指标配置快照无效");
        else if (profile.dutSerial.trimmed().isEmpty())
            reason = QStringLiteral("未录入DUT序列号，无法开始任务");
        else if (targetMv < 0 || targetMv > 300000)
            reason = QStringLiteral("案例电压超出0～300V范围");
        else if (powerSupplyForSlot(slot) == nullptr)
            reason = QStringLiteral("未配置唯一的公共程控电源服务");
        if (!reason.isEmpty()) {
            for (int failedSlot : slotIndices)
                emit testStartFailed(failedSlot, reason);
            return false;
        }
        uniqueSlots.append(slot);
    }

    /* [批次步骤04] 在一项事务中先创建唯一主任务及全部卡槽子任务。 */
    TransactionGuard transaction(Database::instance());
    CalibTask task;
    const bool reusingReports = !originalReports.isEmpty();
    const auto rejectOriginal = [&] {
        transaction.rollback();
        for (int slot : slotIndices)
            emit testStartFailed(slot, QStringLiteral("原工位报告无法继续执行，请重新核对任务状态和配置"));
        return false;
    };
    if (reusingReports && (!transaction || originalReports.size() != slotIndices.size()))
        return rejectOriginal();
    const RelayTestProfile &firstProfile = profiles.first();
    bool sameTemplate = true;
    bool sameCase = true;
    int maximumCycles = 1;
    for (const RelayTestProfile &profile : profiles) {
        sameTemplate = sameTemplate && profile.templateId == firstProfile.templateId;
        sameCase = sameCase && profile.testCaseId == firstProfile.testCaseId;
        maximumCycles = qMax(maximumCycles, int(profile.caseRule.cycleCount));
    }
    task.setRelayTemplateId(sameTemplate ? firstProfile.templateId : -1);
    task.setRelayModel(sameTemplate ? firstProfile.templateName
                                    : QStringLiteral("多型号批次"));
    task.setTestCaseId(sameCase ? firstProfile.testCaseId : -1);
    task.setOperatorName(AuthService::instance()->currentUser().username);
    task.setCycleCount(maximumCycles);
    /* 建库即待执行；MCU接受START_TEST后才推进为RUNNING（见markRunning）。 */
    task.setStatus(QStringLiteral("PENDING"));
    task.setStartTime(QDateTime::currentDateTime());
    if (!transaction || (!reusingReports && !CalibTaskRepo::insert(&task))) {
        for (int slot : slotIndices)
            emit testStartFailed(slot, QStringLiteral("创建实验批次数据库记录失败"));
        return false;
    }

    QList<PendingStartContext> pendingItems;
    for (qsizetype index = 0; index < slotIndices.size(); ++index) {
        PendingStartContext item;
        item.slot = slotIndices.at(index);
        item.taskId = m_nextTaskId++;
        if (m_nextTaskId == 0U)
            m_nextTaskId = 1U;
        item.testMode = static_cast<quint8>(profiles.at(index).caseRule.mode);
        item.calibTaskId = task.id();
        item.profile = profiles.at(index);
        const qint32 targetMv = item.profile.caseRule.mode == RelayCaseRule::Mode::StepUp
            ? item.profile.caseRule.startVoltageMv
            : item.profile.caseRule.ratedVoltageMv;
        item.targetVoltageV = double(targetMv) / 1000.0;

        if (reusingReports) {
            item.subTaskId = originalReports.value(item.slot);
            SubTaskHistoryRow original;
            RelayTestProfile frozen;
            if (!SubTaskRepo::findHistoryById(item.subTaskId, &original) || original.archived
                || original.result == QStringLiteral("PENDING") || original.slot != item.slot
                || original.relaySn != item.profile.dutSerial
                || !TaskRecoveryStore::loadProfile(item.subTaskId, &frozen)
                || !compatibleProfiles(frozen, item.profile)
                || frozen.templateId != item.profile.templateId || frozen.testCaseId != item.profile.testCaseId)
                return rejectOriginal();
            if (task.id().isEmpty())
                task.setId(original.calibTaskId);
            if (original.calibTaskId != task.id())
                return rejectOriginal();
            item.calibTaskId = task.id();
            item.profile = frozen;

            if (frozen.caseRule.mode == RelayCaseRule::Mode::Aging) {
                bool loaded = false;
                const auto summaries = MeasureRecordRepo::summarizeBySubTask(item.subTaskId, nullptr, &loaded);
                if (!loaded)
                    return rejectOriginal();
                for (int cycle = 1; cycle <= frozen.caseRule.cycleCount; ++cycle) {
                    if (!summaries.contains(cycle))
                        break;
                    const auto &rules = summaries[cycle];
                    bool complete = true;
                    for (const auto &rule : frozen.metrics) {
                        if (!rule.required)
                            continue;
                        const auto summary = rules.value(rule.linkId);
                        const bool perContact = rule.itemBit >= 5 && rule.itemBit <= 11 && frozen.contactGroups > 1;
                        if ((perContact ? summary.channelCount : summary.count)
                            < (perContact ? frozen.contactGroups : 1)) {
                            complete = false;
                            break;
                        }
                    }
                    if (!complete)
                        break;
                    item.roundOffset = cycle;
                }
                if (item.roundOffset >= frozen.caseRule.cycleCount)
                    return rejectOriginal();
            }

            auto *db = Database::instance();
            const auto apply = [db](const QString &sql, const QVariantList &values) {
                auto query = db->prepare(sql);
                for (const auto &value : values)
                    query.addBindValue(value);
                return query.exec();
            };
            if (!apply("DELETE FROM measure_record WHERE sub_task_id=? AND cycle_no>?",
                       {item.subTaskId, item.roundOffset})
                || !apply("INSERT OR REPLACE INTO task_resume_offset(sub_task_id,rounds) VALUES(?,?)",
                          {item.subTaskId, item.roundOffset})
                || !apply("UPDATE task_execution_snapshot SET completed_rounds=? WHERE sub_task_id=?",
                          {item.roundOffset, item.subTaskId})
                || !apply("UPDATE sub_task SET protocol_task_id=?, result='PENDING', cycle_count=?,"
                          " pass_count=0, fail_count=0, fail_items=0, finished_at=NULL WHERE sub_task_id=?",
                          {item.taskId, item.roundOffset, item.subTaskId})
                || !apply("UPDATE calib_task SET status='PENDING', end_time=NULL WHERE calib_task_id=?",
                          {item.calibTaskId})
                || !CalibTaskRepo::refreshSummary(item.calibTaskId))
                return rejectOriginal();
            pendingItems.append(item);
            continue;
        }

        SubTask subTask;
        subTask.setCalibTaskId(task.id());
        subTask.setRelayTemplateId(item.profile.templateId);
        subTask.setTestCaseId(item.profile.testCaseId);
        subTask.setModelCodeSnapshot(item.profile.templateCode);
        subTask.setModelNameSnapshot(item.profile.templateName);
        subTask.setTestCaseNameSnapshot(item.profile.testCaseName);
        subTask.setTestCaseVersionSnapshot(item.profile.testCaseVersion);
        subTask.setRelaySn(item.profile.dutSerial.trimmed());
        subTask.setPlannedCycleCount(int(item.profile.caseRule.cycleCount));
        subTask.setProtocolTaskId(item.taskId);
        subTask.setSlot(item.slot);
        item.subTaskId = SubTaskRepo::insert(&subTask);
        if (item.subTaskId.isEmpty()
            || !SubTaskMetricRuleRepo::insertRules(item.subTaskId,
                                                   item.profile.metrics)
            || !TaskRecoveryStore::save(item.subTaskId, item.profile)) {
            transaction.rollback();
            for (int slot : slotIndices)
                emit testStartFailed(slot, QStringLiteral("创建卡槽子任务及判定规则快照失败"));
            return false;
        }
        pendingItems.append(item);
    }
    if (!transaction.commit()) {
        for (int slot : slotIndices)
            emit testStartFailed(slot, QStringLiteral("提交实验批次数据库事务失败"));
        return false;
    }
    m_powerSupplies.first()->reloadSettings();
    ++m_groupGeneration;
    m_groupFailed = false;
    m_sweepStarted = false;
    m_sweepVoltagePending = false;
    m_sharedRequestPreparing = false;
    m_sweepReadySlots.clear();
    m_activeSweeps.clear();
    m_powerRequests.clear();
    for (const auto &item : std::as_const(pendingItems)) {
        m_pendingPowerItems.insert(item.slot, item);
        m_powerSlots.insert(item.slot);
    }
    emit statusChanged(QStringLiteral("批次%1：%2个卡槽共享电源，正在统一预置电压")
                           .arg(task.taskNo()).arg(pendingItems.size()));
    const double target = pendingItems.first().targetVoltageV;
    const bool started = m_powerSupplies.first()->prepareVoltage(target);
    if (!started && !m_powerSlots.isEmpty())
        failSharedPower(QStringLiteral("共享电源预置失败"));
    return started && !m_groupFailed;
}

void RelayTestWorkflowService::reloadPowerSupplySettings()
{
    if (!m_powerSlots.isEmpty()) {
        emit statusChanged(QStringLiteral("共享电源设置将在本批次结束后生效"));
        return;
    }
    if (auto *power = powerSupplyForSlot(0)) power->reloadSettings();
}

bool RelayTestWorkflowService::isPreparing() const
{
    return !m_pendingPowerItems.isEmpty();
}

PowerSupplyService *RelayTestWorkflowService::powerSupplyForSlot(int slot) const
{
    return slot >= 0 && slot < DeviceConnectionService::kMaxSlots && m_powerSupplies.size() == 1
        ? m_powerSupplies.first() : nullptr;
}

void RelayTestWorkflowService::sendPendingStartCommand(int slot)
{
    const PendingStartContext item = m_pendingPowerItems.take(slot);
    if (item.subTaskId.isEmpty())
        return;

    QString errorText;
    auto wireProfile = item.profile;
    wireProfile.caseRule.cycleCount -= item.roundOffset;
    if (!m_command->startTest(item.slot, item.taskId, item.testMode,
                              wireProfile, &errorText)) {
        SubTaskRepo::markAborted(item.subTaskId);
        CalibTaskRepo::refreshSummary(item.calibTaskId);
        const bool outputDisabled = releasePowerForSlot(item.slot);
        emit logGenerated(
            QStringLiteral("卡槽%1任务").arg(item.slot + 1),
            QStringLiteral("任务=%1 | [流程失败] %2；公共输出已关闭=%3（存在其他参与槽时保持输出）")
                .arg(item.taskId)
                .arg(errorText)
                .arg(outputDisabled ? QStringLiteral("成功")
                                    : QStringLiteral("保持输出或关闭失败")));
        emit testStartFailed(item.slot, errorText);
        return;
    }
    m_waitingStarts.insert(item.taskId, item);
    emit statusChanged(
        QStringLiteral("卡槽%1电源已到位，开始命令已下发并等待下位机确认")
            .arg(slot + 1));
}

void RelayTestWorkflowService::failPendingPowerItem(int slot,
                                                    const QString &reason)
{
    const PendingStartContext item = m_pendingPowerItems.take(slot);
    if (item.subTaskId.isEmpty())
        return;
    SubTaskRepo::markAborted(item.subTaskId);
    CalibTaskRepo::refreshSummary(item.calibTaskId);
    const bool outputDisabled = releasePowerForSlot(item.slot);
    emit logGenerated(
        QStringLiteral("卡槽%1任务").arg(item.slot + 1),
        QStringLiteral("任务=%1 | [流程失败] 电源准备失败：%2；公共输出已关闭=%3")
            .arg(item.taskId)
            .arg(reason)
            .arg(outputDisabled ? QStringLiteral("成功")
                                : QStringLiteral("保持输出或关闭失败")));
    emit testStartFailed(item.slot, reason);
    emit statusChanged(QStringLiteral("卡槽%1程控电源准备失败：%2")
                           .arg(slot + 1).arg(reason));
}

void RelayTestWorkflowService::handleVoltageReady(int slot,
                                                  double targetVoltageV,
                                                  double measuredVoltageV)
{
    if (!m_pendingPowerItems.contains(slot))
        return;

    /* [启动步骤07] 本槽连续稳定样本达标后，仅推进本槽协议状态机。 */
    emit logGenerated(
        QStringLiteral("卡槽%1电源").arg(slot + 1),
        QStringLiteral("[流程03] 到压确认：目标%1 V，实测%2 V，进入配置/计划/综合校验")
            .arg(targetVoltageV, 0, 'f', 3)
            .arg(measuredVoltageV, 0, 'f', 3));
    sendPendingStartCommand(slot);
}

void RelayTestWorkflowService::handlePowerPreparationFailed(
    int slot,
    const QString &reason)
{
    failPendingPowerItem(slot, reason);
}

void RelayTestWorkflowService::handleConnectionStateChanged(int slot,
                                                            bool connected)
{
    if (connected) {
        /* 重连后查询本槽当前任务；状态事件用于恢复原sub_task，不创建新任务。 */
        quint32 taskId = 0U;
        for (auto it = m_activeTasks.cbegin(); it != m_activeTasks.cend(); ++it) {
            if (it->slot == slot) {
                taskId = it.key();
                break;
            }
        }
        QString errorText;
        if (!m_command || !m_command->requestTestStatus(slot, taskId, &errorText))
            emit errorOccurred(errorText);
        return;
    }

    // 失联后无法确认该槽K0已经断开，继续公共调压可能重新给它加压，按整组故障处理。
    if (m_powerSlots.contains(slot))
        failSharedPower(QStringLiteral("卡槽%1失联，无法确认支路隔离").arg(slot + 1));
}

void RelayTestWorkflowService::handleTestStartAccepted(int slot,
                                                       quint32 taskId,
                                                       quint8 testMode)
{
    const auto waiting = m_waitingStarts.find(taskId);
    if (waiting == m_waitingStarts.end() || waiting->slot != slot) {
        emit testStartFailed(slot, QStringLiteral("开始应答未找到对应任务快照"));
        return;
    }

    const PendingStartContext accepted = *waiting;
    m_waitingStarts.erase(waiting);
    SubTaskRepo::markStarted(accepted.subTaskId);
    /* 首个卡槽被MCU接受即把批次从待执行推进为执行中。 */
    (void)CalibTaskRepo::markRunning(accepted.calibTaskId);

    ActiveTaskContext active;
    active.slot = slot;
    active.calibTaskId = accepted.calibTaskId;
    active.subTaskId = accepted.subTaskId;
    active.profile = accepted.profile;
    active.roundOffset = accepted.roundOffset;
    active.completedRounds = accepted.roundOffset;
    m_activeTasks.insert(taskId, active);
    /* [启动步骤10] 只有MCU明确接受任务后，工作台才能进入运行状态。 */
    emit testStarted(slot, taskId, testMode,
                     accepted.calibTaskId, accepted.subTaskId);
    emit logGenerated(
        QStringLiteral("卡槽%1任务").arg(slot + 1),
        QStringLiteral("任务=%1 | [流程04] MCU已接受任务，进入三模式计划执行")
            .arg(taskId));
    emit statusChanged(
        QStringLiteral("工位 #%1 已接受任务，任务号=%2，模式=%3")
            .arg(slot + 1)
            .arg(taskId)
            .arg(testMode));
    /* 模式1由Qt主控，接受任务后登记本槽，等整组进入采集阶段再统一调压。 */
    if (accepted.profile.caseRule.mode == RelayCaseRule::Mode::StepUp)
        beginSweep(slot, taskId, accepted.profile.caseRule);
    tryBeginSharedSweep();
}

void RelayTestWorkflowService::handleTestStartRejected(
    int slot,
    quint32 taskId,
    quint8 result,
    const QString &reason)
{
    const auto waitingItem = m_waitingStarts.constFind(taskId);
    if (waitingItem == m_waitingStarts.cend() || waitingItem->slot != slot) return;
    // ACK超时不能证明未启动，先关闭公共输出并停止全组，避免未知槽继续带电。
    if (result == 0xFFU) {
        failSharedPower(QStringLiteral("卡槽%1启动结果未知：%2").arg(slot + 1).arg(reason));
        return;
    }
    const PendingStartContext rejected = m_waitingStarts.take(taskId);
    if (!rejected.subTaskId.isEmpty()) {
        SubTaskRepo::markAborted(rejected.subTaskId);
        CalibTaskRepo::refreshSummary(rejected.calibTaskId);
    }
    const bool outputDisabled = releasePowerForSlot(slot);
    emit logGenerated(
        QStringLiteral("卡槽%1任务").arg(slot + 1),
        QStringLiteral("任务=%1 | [流程失败] %2；公共输出已关闭=%3（存在其他参与槽时保持输出）")
            .arg(taskId)
            .arg(reason)
            .arg(outputDisabled ? QStringLiteral("成功")
                                : QStringLiteral("保持输出或关闭失败")));
    /* MCU拒绝或应答超时时统一恢复工作台，不让UI解释协议结果码。 */
    emit testStartFailed(slot, reason);
    emit statusChanged(
        QStringLiteral("工位 #%1 开始任务失败：%2（任务号=%3，结果=%4）")
            .arg(slot + 1)
            .arg(reason)
            .arg(taskId)
            .arg(result));
}

bool RelayTestWorkflowService::restoreActiveTask(int slot, const BacpRelayTestCodec::StateChanged &state)
{
    if (!state.taskId || state.state < 1 || state.state > 8) return false;
    RecoverableTask recovered; QString error;
    if (!TaskRecoveryStore::load(slot, state.taskId, &recovered, &error)) {
        emit errorOccurred(QStringLiteral("工位%1无法接管：%2").arg(slot+1).arg(error)); return false;
    }
    for (const auto &context : std::as_const(m_activeTasks)) {
        if (context.slot==slot || !compatibleProfiles(context.profile, recovered.profile)) {
            emit errorOccurred(QStringLiteral("恢复任务与当前公共电源组不兼容，禁止自动调压")); return false;
        }
    }
    // Qt主控扫描在进程退出时丢失到压/驻留的现场，不能重新播放升压动作。
    if (recovered.profile.caseRule.mode==RelayCaseRule::Mode::StepUp) {
        emit errorOccurred(QStringLiteral("步进扫描无法无损接管，请终止板卡任务后从报告重新试验")); return false;
    }
    ActiveTaskContext context;
    context.slot=slot; context.calibTaskId=recovered.calibTaskId; context.subTaskId=recovered.subTaskId;
    context.profile=recovered.profile; context.completedRounds=recovered.completedRounds;
    context.roundOffset = recovered.roundOffset;
    if (!SubTaskRepo::markStarted(context.subTaskId) || !CalibTaskRepo::markRunning(context.calibTaskId)) {
        emit errorOccurred(QStringLiteral("恢复任务状态提交失败，未接管")); return false;
    }
    m_activeTasks.insert(state.taskId,context); m_powerSlots.insert(slot); m_recoverySlots.remove(slot);
    emit testRestored(slot,state.taskId,context.calibTaskId,context.subTaskId,context.profile);
    tryPrepareSharedRequest();
    emit statusChanged(QStringLiteral("工位%1已恢复原任务%2，继续接收；断线期间数据须检查完整性").arg(slot+1).arg(state.taskId));
    return true;
}

void RelayTestWorkflowService::handleStateChanged(
    int slot,
    const BacpRelayTestCodec::StateChanged &state)
{
    if (state.taskId == 0U && state.state == 0U) {
        if (m_recoverySlots.contains(slot)) {
            auto q = Database::instance()->prepare("SELECT sub_task_id,calib_task_id FROM sub_task WHERE slot=? AND result='PENDING' AND protocol_task_id<>0");
            q.addBindValue(slot);
            if (q.exec()) {
                QList<QPair<QString,QString>> stale;
                while(q.next()) stale.append({q.value(0).toString(),q.value(1).toString()});
                q.finish();
                for (const auto &ids:stale) {
                    if (!SubTaskRepo::markAborted(ids.first) || !CalibTaskRepo::refreshSummary(ids.second)) {
                        m_storageFailed=true; emit errorOccurred(QStringLiteral("未完成任务收尾保存失败")); return;
                    }
                }
                m_recoverySlots.remove(slot);
                tryPrepareSharedRequest();
            } else { m_storageFailed=true; emit errorOccurred(QStringLiteral("读取未完成任务失败")); return; }
            emit statusChanged(QStringLiteral("工位%1板卡为空闲，原未完成任务保留为中止报告，未重新启动").arg(slot+1));
        }
        /* MCU明确返回空闲：清理由断线遗留的原sub_task，禁止重新创建任务。 */
        for (auto it = m_activeTasks.begin(); it != m_activeTasks.end(); ++it) {
            if (it->slot != slot)
                continue;
            const ActiveTaskContext context = it.value();
            const quint32 staleTaskId = it.key();
            m_activeTasks.erase(it);
            finishAbortedTask(context);
            clearSweepForSlot(slot);
            /* 断线遗留任务在重连确认终止后收尾，同样必须先收任务再断电源。 */
            (void)releasePowerForSlot(slot);
            emit statusChanged(
                QStringLiteral("工位 #%1 重连后下位机为空闲，原任务%2已安全终止")
                    .arg(slot + 1).arg(staleTaskId));
            return;
        }
        emit statusChanged(QStringLiteral("工位 #%1 下位机空闲").arg(slot + 1));
        return;
    }
    if (!m_activeTasks.contains(state.taskId) && m_recoverySlots.contains(slot))
        restoreActiveTask(slot, state);
    auto active = m_activeTasks.find(state.taskId);
    if (active == m_activeTasks.cend() || active->slot != slot) {
        emit logGenerated(QStringLiteral("试验状态"),
                          QStringLiteral("忽略未关联任务%1的状态事件")
                              .arg(state.taskId));
        return;
    }
    const int rounds = qBound(active->completedRounds, active->roundOffset + int(state.cycleIndex), int(active->profile.caseRule.cycleCount));
    if (rounds != active->completedRounds) {
        if (!TaskRecoveryStore::updateProgress(active->subTaskId, rounds)) {
            m_storageFailed = true; failSharedPower(QStringLiteral("运行进度保存失败")); return;
        }
        active->completedRounds = rounds;
    }
    if (active->profile.caseRule.mode == RelayCaseRule::Mode::StepUp) {
        for (const auto &step : active->profile.workflow.steps) {
            if (step.code.trimmed().toUpper() == QStringLiteral("LOOP_STEP_VOLTAGE")
                && step.order == state.stepOrder && state.state == 6U) {
                m_sweepReadySlots.insert(slot);
                tryBeginSharedSweep();
                break;
            }
        }
    }
    emit stateChanged(slot, state.state, state.stepOrder,
                      quint16(rounds), quint16(rounds * 1000 / active->profile.caseRule.cycleCount));
    emit logGenerated(QStringLiteral("试验状态"),
                      QStringLiteral("工位#%1 任务=%2 状态=%3 步骤=%4 轮次=%5 进度=%6‰")
                          .arg(slot + 1)
                          .arg(state.taskId)
                          .arg(state.state)
                          .arg(state.stepOrder)
                          .arg(state.cycleIndex)
                          .arg(state.progressPermille));
}

void RelayTestWorkflowService::handleTestFinished(
    int slot,
    const BacpRelayTestCodec::TestFinished &finished)
{
    const auto active = m_activeTasks.find(finished.taskId);
    if (active == m_activeTasks.end() || active->slot != slot) {
        emit logGenerated(QStringLiteral("试验状态"),
                          QStringLiteral("忽略未关联任务%1的完成事件")
                              .arg(finished.taskId));
        return;
    }
    if (m_finishingTasks.contains(finished.taskId)) return;
    const ActiveTaskContext context = active.value();
    if (m_measurementWriter && m_measurementWriter->pendingCount(context.subTaskId) > 0) {
        m_finishingTasks.insert(finished.taskId);
        m_measurementWriter->afterDrained(context.subTaskId, [this, slot, finished](bool ok) {
            m_finishingTasks.remove(finished.taskId);
            if (ok && !m_storageFailed) handleTestFinished(slot, finished);
        });
        return;
    }
    /* 在数据库内按轮次和规则汇总，不把记录行物化到界面线程。 */
    const int totalCompleted = qMin(int(context.profile.caseRule.cycleCount),
                                    context.roundOffset + int(finished.completedCycles));
    const QHash<int, QHash<int, MeasureCycleSummary>> byCycle =
        MeasureRecordRepo::summarizeBySubTask(context.subTaskId);
    quint16 failMetricMask = 0U;
    int passCycles = 0;
    int failCycles = 0;

    /* MCU的result=1只表示执行完成；每一轮仍须按任务冻结规则检查必测项与阈值。 */
    if (finished.result == 1U && finished.completedCycles > 0U) {
        for (int cycle = 1; cycle <= totalCompleted; ++cycle) {
            bool cyclePassed = true;
            for (const RelayMetricRule &rule : context.profile.metrics) {
                if (!rule.required)
                    continue;
                const MeasureCycleSummary summary = byCycle.value(cycle).value(rule.linkId);
                int requiredCount = 1;
                if (rule.itemBit == 5 || (rule.itemBit >= 6 && rule.itemBit <= 11))
                    requiredCount = context.profile.contactGroups;
                const int actualCount = requiredCount > 1 ? summary.channelCount : summary.count;
                if (actualCount < requiredCount || !summary.passed) {
                    cyclePassed = false;
                    failMetricMask |= quint16(1U << rule.itemBit);
                }
            }
            if (cyclePassed)
                ++passCycles;
            else
                ++failCycles;
        }
    } else {
        /* 停止、故障或零轮完成均属于执行失败，不使用MCU的指标位图作合格判定。 */
        failCycles = qMax(1, totalCompleted);
        failMetricMask = context.profile.requiredMetricMask;
    }

    bool passed = finished.result == 1U
        && (context.roundOffset == 0 || totalCompleted == context.profile.caseRule.cycleCount)
        && failCycles == 0
        && passCycles == totalCompleted;
    if (!SubTaskRepo::markFinished(context.subTaskId,
                                   passed ? QStringLiteral("PASS")
                                          : QStringLiteral("FAIL"),
                                   passCycles, failCycles,
                                   int(failMetricMask))) {
        passed = false;
        m_storageFailed = true;
        emit errorOccurred(QStringLiteral("任务%1最终判定写入数据库失败")
                               .arg(finished.taskId));
    }
    (void)CalibTaskRepo::refreshSummary(context.calibTaskId);
    emit testFinished(slot, passed, totalCompleted,
                      failMetricMask);
    m_activeTasks.erase(active);
    m_powerRequests.remove(slot);
    /* 任务已终结：无论正常收尾还是故障终止，本槽扫描状态机一并清理。 */
    clearSweepForSlot(slot);
    const bool outputDisabled = releasePowerForSlot(slot);
    emit logGenerated(
        QStringLiteral("卡槽%1任务").arg(slot + 1),
        QStringLiteral("任务=%1 | [流程完成] Qt判定=%2，完成轮次=%3，失败位图=0x%4，公共输出已关闭=%5")
            .arg(finished.taskId)
            .arg(passed ? QStringLiteral("通过") : QStringLiteral("不通过"))
            .arg(finished.completedCycles)
            .arg(failMetricMask, 4, 16, QLatin1Char('0'))
            .arg(outputDisabled ? QStringLiteral("成功")
                                : QStringLiteral("保持输出或关闭失败")));
    emit statusChanged(
        QStringLiteral("工位 #%1 任务结束：%2，完成轮次=%3")
            .arg(slot + 1)
            .arg(passed ? QStringLiteral("通过") : QStringLiteral("不通过"))
            .arg(finished.completedCycles));
}

void RelayTestWorkflowService::handlePowerRequest(
    int slot,
    const BacpRelayTestCodec::PowerRequest &request)
{
    auto active = m_activeTasks.find(request.taskId);
    if (active == m_activeTasks.end() || active->slot != slot) {
        emit logGenerated(QStringLiteral("试验状态"),
                          QStringLiteral("忽略未关联任务%1的电源请求")
                              .arg(request.taskId));
        return;
    }

    /* request_id在同一任务内只能递增；重复、过期请求不得重新驱动电源。 */
    if (request.requestId == 0U
        || request.requestId <= active->lastPowerRequestId) {
        emit logGenerated(QStringLiteral("试验状态"),
                          QStringLiteral("忽略任务%1重复或过期的电源请求%2")
                              .arg(request.taskId).arg(request.requestId));
        return;
    }
    if (m_powerRequests.contains(slot)) {
        emit logGenerated(QStringLiteral("试验状态"),
                          QStringLiteral("工位#%1仍有电源请求执行中，忽略请求%2")
                              .arg(slot + 1).arg(request.requestId));
        return;
    }
    active->lastPowerRequestId = request.requestId;

    PendingPowerRequest pending;
    pending.taskId = request.taskId;
    pending.requestId = request.requestId;
    pending.targetVoltageMv = request.targetVoltageMv;
    pending.timeoutMs = request.timeoutMs;
    m_powerRequests.insert(slot, pending);

    emit powerAppliedRequired(slot, request.taskId, request.requestId,
                              request.targetVoltageMv, request.timeoutMs);
    const quint64 generation = m_groupGeneration;
    QTimer::singleShot(int(qMin<quint32>(qMax<quint32>(1, request.timeoutMs), 120000U)),
                       this, [this, slot, taskId = request.taskId, requestId = request.requestId, generation]() {
        const auto pending = m_powerRequests.constFind(slot);
        if (generation == m_groupGeneration && pending != m_powerRequests.cend()
            && pending->taskId == taskId && pending->requestId == requestId)
            failSharedPower(QStringLiteral("共享电源同步请求超时"));
    });
    tryPrepareSharedRequest();
}

void RelayTestWorkflowService::handleFaultEvent(
    int slot,
    const BacpRelayTestCodec::FaultEvent &fault)
{
    const auto active = m_activeTasks.constFind(fault.taskId);
    if (active == m_activeTasks.cend() || active->slot != slot) {
        emit logGenerated(QStringLiteral("试验状态"),
                          QStringLiteral("忽略未关联任务%1的故障事件")
                              .arg(fault.taskId));
        return;
    }
    const QString message =
        QStringLiteral("工位#%1 任务%2 故障码0x%3 状态%4 步骤%5")
            .arg(slot + 1)
            .arg(fault.taskId)
            .arg(fault.faultCode, 4, 16, QLatin1Char('0'))
            .arg(fault.state)
            .arg(fault.stepOrder);
    if (fault.faultCode == 0x0201U || fault.faultCode == 0x0202U)
        failSharedPower(message);
    emit faultEventOccurred(slot, fault.taskId, fault.faultCode, message);
    emit logGenerated(QStringLiteral("试验故障"), message);
}

void RelayTestWorkflowService::handlePowerRequestReady(
    int slot,
    double targetVoltageV,
    double measuredVoltageV)
{
    const auto request = m_powerRequests.find(slot);
    if (request == m_powerRequests.end())
        return;
    const PendingPowerRequest pending = request.value();
    if (qAbs(double(pending.targetVoltageMv) / 1000.0 - targetVoltageV) > 0.001) return;
    m_powerRequests.erase(request);

    const qint32 actualVoltageMv = qint32(measuredVoltageV * 1000.0);
    QString errorText;
    if (!m_command->sendPowerApplied(slot, pending.taskId, pending.requestId,
                                     pending.targetVoltageMv,
                                     actualVoltageMv, 1, &errorText)) {
        failSharedPower(
            QStringLiteral("工位 #%1 电源到位但 POWER_APPLIED 发送失败：%2")
                .arg(slot + 1).arg(errorText));
        return;
    }
    emit logGenerated(
        QStringLiteral("卡槽%1电源").arg(slot + 1),
        QStringLiteral("运行中到压：目标%1 V，实测%2 V，已回送 POWER_APPLIED")
            .arg(targetVoltageV, 0, 'f', 3)
            .arg(measuredVoltageV, 0, 'f', 3));
}

void RelayTestWorkflowService::handlePowerRequestFailed(int slot,
                                                        const QString &reason)
{
    const auto request = m_powerRequests.find(slot);
    if (request == m_powerRequests.end())
        return;
    const PendingPowerRequest pending = request.value();
    m_powerRequests.erase(request);

    QString errorText;
    (void)m_command->sendPowerApplied(
        slot, pending.taskId, pending.requestId,
        pending.targetVoltageMv, 0, 0, &errorText);
    emit statusChanged(
        QStringLiteral("工位 #%1 运行中电源准备失败：%2")
            .arg(slot + 1).arg(reason));
    emit faultEventOccurred(slot, pending.taskId, 0U,
                            QStringLiteral("运行中电源准备失败：%1").arg(reason));
}

void RelayTestWorkflowService::beginSweep(int slot, quint32 taskId, const RelayCaseRule &rule)
{
    SweepContext sweep;
    sweep.taskId = taskId;
    sweep.dwellMs = rule.stableTimeMs;
    for (qint64 mv = rule.startVoltageMv; mv < rule.maxVoltageMv; mv += rule.stepVoltageMv)
        sweep.ascentMv.append(qint32(mv));
    sweep.ascentMv.append(rule.maxVoltageMv);
    m_activeSweeps.insert(slot, sweep);
    // 任一板ACK不意味着其余板已闭合K0，须等所有参与槽到达采集步骤。
    tryBeginSharedSweep();
}

void RelayTestWorkflowService::tryBeginSharedSweep()
{
    if (m_groupFailed || m_sweepStarted || m_initialDispatch || m_powerSlots.isEmpty()
        || !m_pendingPowerItems.isEmpty() || !m_waitingStarts.isEmpty()) return;
    for (int slot : m_powerSlots) {
        if (!m_activeSweeps.contains(slot) || !m_sweepReadySlots.contains(slot)) return;
    }
    m_sweepStarted = true;
    m_sharedSweep = m_activeSweeps.cbegin().value();
    issueSweepPoint(-1);
}

void RelayTestWorkflowService::issueSweepPoint(int)
{
    if (!m_sweepStarted || m_groupFailed || m_powerSlots.isEmpty()) return;
    m_sweepVoltagePending = true;
    const double target = double(m_sharedSweep.ascentMv.at(m_sharedSweep.pointIndex)) / 1000.0;
    if (!m_powerSupplies.first()->prepareVoltage(target) && !m_groupFailed)
        failSharedPower(QStringLiteral("共享步进电源设压失败"));
}

void RelayTestWorkflowService::advanceSweepAfterDwell(int, quint32 serial)
{
    if (!m_sweepStarted || m_groupFailed || m_sharedSweep.dwellSerial != serial) return;
    if (++m_sharedSweep.pointIndex < m_sharedSweep.ascentMv.size()) {
        issueSweepPoint(-1);
        return;
    }
    // 全组只扫一次；末点保持供电，逐槽序列结束后等板端安全收尾。
    m_sweepStarted = false;
    const auto sweeps = m_activeSweeps;
    m_activeSweeps.clear();
    for (auto it = sweeps.cbegin(); it != sweeps.cend(); ++it) {
        QString error;
        if (!m_command->sendStepSequenceEnd(it.key(), it->taskId, m_sharedSweep.lastActualMv, &error)) {
            failSharedPower(QStringLiteral("步进结束通知发送失败：%1").arg(error));
            return;
        }
    }
}

void RelayTestWorkflowService::handleSweepPointReady(int, double target, double measured)
{
    if (!m_sweepStarted || !m_sweepVoltagePending || m_groupFailed) return;
    const qint32 expected = m_sharedSweep.ascentMv.at(m_sharedSweep.pointIndex);
    if (qAbs(target * 1000.0 - expected) > 0.5) return;
    m_sweepVoltagePending = false;
    m_sharedSweep.lastActualMv = qRound(measured * 1000.0);
    const quint32 serial = ++m_sharedSweep.dwellSerial;
    const quint64 generation = m_groupGeneration;
    QTimer::singleShot(int(m_sharedSweep.dwellMs), this, [this, serial, generation]() {
        if (generation == m_groupGeneration) advanceSweepAfterDwell(-1, serial);
    });
}

void RelayTestWorkflowService::handleSweepPointFailed(int, const QString &reason)
{
    failSharedPower(reason);
}

void RelayTestWorkflowService::abortSweep(int slot, quint32, const QString &)
{
    stopTest(slot);
}

void RelayTestWorkflowService::clearSweepForSlot(int slot)
{
    m_activeSweeps.remove(slot);
    m_sweepReadySlots.remove(slot);
}

bool RelayTestWorkflowService::compatibleProfiles(const RelayTestProfile &a, const RelayTestProfile &b)
{
    const auto &x = a.caseRule; const auto &y = b.caseRule;
    if (x.mode != y.mode || x.ratedVoltageMv != y.ratedVoltageMv
        || x.currentLimitUa != y.currentLimitUa || x.stableTimeMs != y.stableTimeMs
        || x.energizeTimeMs != y.energizeTimeMs || x.deenergizeTimeMs != y.deenergizeTimeMs
        || x.actionTimeoutMs != y.actionTimeoutMs || x.cycleCount != y.cycleCount
        || x.cycleDelayMs != y.cycleDelayMs) return false;
    if (x.mode == RelayCaseRule::Mode::StepUp
        && (x.startVoltageMv != y.startVoltageMv || x.maxVoltageMv != y.maxVoltageMv
            || x.stepVoltageMv != y.stepVoltageMv || x.stepVoltageMv <= 0
            || x.startVoltageMv < 0 || x.maxVoltageMv < x.startVoltageMv
            || x.maxVoltageMv > 300000 || x.stableTimeMs == 0)) return false;
    if (a.workflow.steps.size() != b.workflow.steps.size()) return false;
    for (qsizetype i = 0; i < a.workflow.steps.size(); ++i) {
        const auto &u = a.workflow.steps.at(i); const auto &v = b.workflow.steps.at(i);
        if (u.order != v.order || u.code != v.code || u.owner != v.owner
            || u.state != v.state || u.inCycle != v.inCycle || u.parameters != v.parameters) return false;
    }
    return true;
}

void RelayTestWorkflowService::handleSharedVoltageReady(double target, double measured)
{
    if (m_groupFailed) return;
    if (!m_pendingPowerItems.isEmpty()) {
        const auto participatingSlots = m_pendingPowerItems.keys();
        m_initialDispatch = true;
        for (int slot : participatingSlots) {
            if (m_groupFailed) break;
            handleVoltageReady(slot, target, measured);
        }
        m_initialDispatch = false;
        const quint64 generation = m_groupGeneration;
        QTimer::singleShot(30000, this, [this, generation]() {
            if (generation == m_groupGeneration && !m_powerSlots.isEmpty()
                && (!m_waitingStarts.isEmpty()
                    || (!m_activeSweeps.isEmpty() && !m_sweepStarted)))
                failSharedPower(QStringLiteral("共享电源组等待板卡就绪超时"));
        });
        tryBeginSharedSweep();
    } else if (m_sweepVoltagePending) {
        handleSweepPointReady(-1, target, measured);
    } else if (m_sharedRequestPreparing) {
        m_sharedRequestPreparing = false;
        const auto participatingSlots = m_powerRequests.keys();
        for (int slot : participatingSlots) handlePowerRequestReady(slot, target, measured);
    }
}

void RelayTestWorkflowService::tryPrepareSharedRequest()
{
    if (!m_recoverySlots.isEmpty() || m_groupFailed || m_sharedRequestPreparing || m_powerRequests.isEmpty()
        || m_sweepStarted || !m_activeSweeps.isEmpty()
        || !m_waitingStarts.isEmpty() || !m_pendingPowerItems.isEmpty()) return;
    const qint32 target = m_powerRequests.cbegin()->targetVoltageMv;
    for (int slot : m_powerSlots) {
        const auto pending = m_powerRequests.constFind(slot);
        if (pending == m_powerRequests.cend()) return;
        if (pending->targetVoltageMv != target) {
            failSharedPower(QStringLiteral("卡槽请求的公共电压不一致"));
            return;
        }
    }
    m_sharedRequestPreparing = true;
    if (!m_powerSupplies.first()->prepareVoltage(double(target)/1000.0) && !m_groupFailed)
        failSharedPower(QStringLiteral("公共电源运行期调压失败"));
}

bool RelayTestWorkflowService::releasePowerForSlot(int slot)
{
    m_powerSlots.remove(slot);
    m_powerRequests.remove(slot);
    if (!m_powerSlots.isEmpty() || !m_recoverySlots.isEmpty()) {
        const quint64 generation = m_groupGeneration;
        QTimer::singleShot(0, this, [this, generation]() {
            if (generation != m_groupGeneration) return;
            tryBeginSharedSweep();
            tryPrepareSharedRequest();
        });
        return false;
    }
    ++m_groupGeneration;
    m_sweepStarted = false;
    m_sweepVoltagePending = false;
    m_sharedRequestPreparing = false;
    m_activeSweeps.clear();
    m_sweepReadySlots.clear();
    if (auto *power = powerSupplyForSlot(slot)) return power->disableOutput();
    return false;
}

void RelayTestWorkflowService::failSharedPower(const QString &reason)
{
    if (m_abortingGroup || m_powerSlots.isEmpty()) return;
    m_abortingGroup = true;
    m_groupFailed = true;
    ++m_groupGeneration;
    m_sweepStarted = false;
    m_sweepVoltagePending = false;
    m_sharedRequestPreparing = false;
    const auto preparing = m_pendingPowerItems;
    const auto waiting = m_waitingStarts;
    const auto active = m_activeTasks;
    m_pendingPowerItems.clear(); m_waitingStarts.clear(); m_activeTasks.clear();
    m_activeSweeps.clear(); m_sweepReadySlots.clear(); m_powerRequests.clear();
    m_powerSlots.clear();
    // 先发各支路关断命令；公共故障无需等待失联支路确认，立即关闭公共输出兜底。
    for (const auto &item : waiting) {
        QString error; m_command->stopTest(item.slot, item.taskId, 3U, &error);
    }
    for (auto it = active.cbegin(); it != active.cend(); ++it) {
        QString error; m_command->stopTest(it->slot, it.key(), 3U, &error);
    }
    const bool disabled = m_powerSupplies.first()->disableOutput();
    for (const auto &item : preparing) {
        SubTaskRepo::markAborted(item.subTaskId); CalibTaskRepo::refreshSummary(item.calibTaskId);
        emit testStartFailed(item.slot, reason);
    }
    for (const auto &item : waiting) {
        SubTaskRepo::markAborted(item.subTaskId); CalibTaskRepo::refreshSummary(item.calibTaskId);
        emit testStartFailed(item.slot, reason);
    }
    for (const auto &item : active) finishAbortedTask(item);
    m_abortingGroup = false;
    emit errorOccurred(QStringLiteral("共享电源组停止：%1；公共输出关断命令%2")
                           .arg(reason, disabled ? QStringLiteral("已发送") : QStringLiteral("发送失败")));
}

bool RelayTestWorkflowService::stopTest(int slot)
{
    for (auto it = m_activeTasks.cbegin(); it != m_activeTasks.cend(); ++it) {
        if (it->slot != slot) continue;
        const quint32 taskId = it.key();
        QString error;
        if (!m_command->stopTest(slot, taskId, 1U, &error)) {
            failSharedPower(QStringLiteral("单槽停止命令发送失败：%1").arg(error));
            return false;
        }
        // 在TEST_FINISHED确认K0/NMOS已断开前仍将该槽保留在公共电源组。
        const quint64 generation = m_groupGeneration;
        QTimer::singleShot(5000, this, [this, taskId, generation]() {
            if (generation == m_groupGeneration && m_activeTasks.contains(taskId))
                failSharedPower(QStringLiteral("单槽停止未确认，无法确认支路隔离"));
        });
        return true;
    }
    return false;
}

void RelayTestWorkflowService::ensureMeasurementWriter()
{
    if (m_measurementWriter) return;
    m_measurementWriter = new MeasurementWriter(Database::instance()->filePath(), this);
    connect(m_measurementWriter,&MeasurementWriter::batchCommitted,this,[this](int) {
        if(m_connection && m_measurementWriter->pendingCount()<=1024)
            m_connection->setReceptionPaused(false);
    });
    connect(m_measurementWriter, &MeasurementWriter::writeFailed, this, [this](const QString &error) {
        if(m_connection)m_connection->setReceptionPaused(false);
        m_storageFailed = true;
        emit errorOccurred(error);
        failSharedPower(QStringLiteral("测量写入失败，停止试验并保留未提交结果"));
    });
}

void RelayTestWorkflowService::finishAbortedTask(const ActiveTaskContext &context)
{
    const auto complete = [this, context](bool) {
        if (!SubTaskRepo::markAborted(context.subTaskId))
            emit errorOccurred(QStringLiteral("中止任务状态保存失败：%1").arg(context.subTaskId));
        CalibTaskRepo::refreshSummary(context.calibTaskId);
        emit testFinished(context.slot, false, 0, context.profile.requiredMetricMask);
    };
    if (m_measurementWriter) m_measurementWriter->afterDrained(context.subTaskId, complete);
    else complete(true);
}
