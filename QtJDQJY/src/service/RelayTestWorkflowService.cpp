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

    /* 连接服务仅向本编排器提供在线状态，UI无需处理启动阶段掉线保护。 */
    if (m_connection != nullptr) {
        connect(m_connection, &DeviceConnectionService::connectionStateChanged,
                this, &RelayTestWorkflowService::handleConnectionStateChanged);
    }

    /* 每台电源的无槽位底层信号在此补充槽位身份，避免UI和状态机混淆来源。 */
    for (PowerSupplyService *powerSupply : std::as_const(m_powerSupplies)) {
        if (powerSupply == nullptr)
            continue;
        const int slot = powerSupply->slot();
        connect(powerSupply, &PowerSupplyService::measuredVoltageChanged,
                this, [this, slot](double voltageV) {
            emit measuredVoltageChanged(slot, voltageV);
        });
        connect(powerSupply, &PowerSupplyService::voltageReady,
                this, [this, slot](double targetVoltageV, double measuredVoltageV) {
            handleVoltageReady(slot, targetVoltageV, measuredVoltageV);
        });
        connect(powerSupply, &PowerSupplyService::preparationFailed,
                this, [this, slot](const QString &reason) {
            handlePowerPreparationFailed(slot, reason);
        });
        connect(powerSupply, &PowerSupplyService::voltageReady,
                this, [this, slot](double targetVoltageV, double measuredVoltageV) {
            handlePowerRequestReady(slot, targetVoltageV, measuredVoltageV);
        });
        connect(powerSupply, &PowerSupplyService::preparationFailed,
                this, [this, slot](const QString &reason) {
            handlePowerRequestFailed(slot, reason);
        });
        /* 模式1步进扫描状态机同样消费到压/失败事件，各自按槽位哈希过滤。 */
        connect(powerSupply, &PowerSupplyService::voltageReady,
                this, [this, slot](double targetVoltageV, double measuredVoltageV) {
            handleSweepPointReady(slot, targetVoltageV, measuredVoltageV);
        });
        connect(powerSupply, &PowerSupplyService::preparationFailed,
                this, [this, slot](const QString &reason) {
            handleSweepPointFailed(slot, reason);
        });
        connect(powerSupply, &PowerSupplyService::logGenerated,
                this, [this, slot](const QString &message) {
            emit logGenerated(QStringLiteral("卡槽%1电源").arg(slot + 1), message);
        });
        connect(powerSupply, &PowerSupplyService::errorOccurred,
                this, [this, slot](const QString &message) {
            emit logGenerated(QStringLiteral("卡槽%1电源错误").arg(slot + 1), message);
            emit errorOccurred(message);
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
            record.setCycleNo(qMax(1, int(result.cycleIndex)));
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
            if (!MeasureRecordRepo::insert(&record)) {
                emit errorOccurred(QStringLiteral("任务%1指标bit%2写入数据库失败")
                                       .arg(result.taskId).arg(result.itemBit));
                return;
            }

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
    const QList<RelayTestProfile> &profiles)
{
    /* [批次步骤01] 校验批次参数和依赖服务，禁止建立空批次。 */
    if (m_connection == nullptr || m_command == nullptr || m_powerSupplies.isEmpty()) {
        for (int slot : slotIndices)
            emit testStartFailed(slot, QStringLiteral("试验启动服务尚未完整初始化"));
        return false;
    }
    if (slotIndices.isEmpty() || slotIndices.size() != profiles.size()) {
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

    /* [批次步骤03] 校验每个卡槽、配置和本槽独立程控电源。 */
    QList<int> uniqueSlots;
    for (qsizetype index = 0; index < slotIndices.size(); ++index) {
        const int slot = slotIndices.at(index);
        const RelayTestProfile &profile = profiles.at(index);
        const qint32 targetMv = profile.caseRule.mode == RelayCaseRule::Mode::StepUp
            ? profile.caseRule.startVoltageMv : profile.caseRule.ratedVoltageMv;
        QString reason;
        if (slot < 0 || uniqueSlots.contains(slot))
            reason = QStringLiteral("批次包含无效或重复卡槽");
        else if (!m_connection->isConnected(slot))
            reason = QStringLiteral("当前工位未连接，无法开始任务");
        else if (!profile.isValid())
            reason = QStringLiteral("型号、案例或指标配置快照无效");
        else if (profile.dutSerial.trimmed().isEmpty())
            reason = QStringLiteral("未录入DUT序列号，无法开始任务");
        else if (targetMv < 0)
            reason = QStringLiteral("案例中的程控电源目标电压不能为负数");
        else if (powerSupplyForSlot(slot) == nullptr)
            reason = QStringLiteral("当前卡槽未配置独立程控电源服务");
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
    if (!transaction || !CalibTaskRepo::insert(&task)) {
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
                                                   item.profile.metrics)) {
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
    for (const PendingStartContext &item : std::as_const(pendingItems))
        m_pendingPowerItems.insert(item.slot, item);

    emit statusChanged(
        QStringLiteral("实验批次%1包含%2个卡槽，各卡槽正在独立准备程控电源")
            .arg(task.taskNo()).arg(pendingItems.size()));
    emit logGenerated(
        QStringLiteral("试验流程"),
        QStringLiteral("[流程01] 已创建批次%1，共%2个卡槽；开始独立预置程控电源")
            .arg(task.taskNo()).arg(pendingItems.size()));

    /* [批次步骤05] 并行设置各卡槽独立电源；每槽到压后立即独立下发任务。 */
    bool anyPreparationStarted = false;
    for (const PendingStartContext &item : std::as_const(pendingItems)) {
        PowerSupplyService *powerSupply = powerSupplyForSlot(item.slot);
        emit logGenerated(
            QStringLiteral("卡槽%1任务").arg(item.slot + 1),
            QStringLiteral("任务=%1 | [流程02] 预置程控电源至%2V")
                .arg(item.taskId)
                .arg(item.targetVoltageV, 0, 'f', 3));
        if (powerSupply != nullptr && powerSupply->prepareVoltage(item.targetVoltageV)) {
            anyPreparationStarted = true;
            continue;
        }
        if (m_pendingPowerItems.contains(item.slot))
            failPendingPowerItem(item.slot, QStringLiteral("本卡槽程控电源启动失败"));
    }
    return anyPreparationStarted;
}

void RelayTestWorkflowService::reloadPowerSupplySettings()
{
    for (PowerSupplyService *powerSupply : std::as_const(m_powerSupplies)) {
        if (powerSupply != nullptr)
            powerSupply->reloadSettings();
    }
}

bool RelayTestWorkflowService::isPreparing() const
{
    return !m_pendingPowerItems.isEmpty();
}

PowerSupplyService *RelayTestWorkflowService::powerSupplyForSlot(int slot) const
{
    for (PowerSupplyService *powerSupply : m_powerSupplies) {
        if (powerSupply != nullptr && powerSupply->slot() == slot)
            return powerSupply;
    }
    return nullptr;
}

void RelayTestWorkflowService::sendPendingStartCommand(int slot)
{
    const PendingStartContext item = m_pendingPowerItems.take(slot);
    if (item.subTaskId.isEmpty())
        return;

    QString errorText;
    if (!m_command->startTest(item.slot, item.taskId, item.testMode,
                              item.profile, &errorText)) {
        SubTaskRepo::markAborted(item.subTaskId);
        CalibTaskRepo::refreshSummary(item.calibTaskId);
        PowerSupplyService *powerSupply = powerSupplyForSlot(item.slot);
        const bool outputDisabled = powerSupply != nullptr
            && powerSupply->disableOutput();
        emit logGenerated(
            QStringLiteral("卡槽%1任务").arg(item.slot + 1),
            QStringLiteral("任务=%1 | [流程失败] %2；程控电源输出关闭=%3")
                .arg(item.taskId)
                .arg(errorText)
                .arg(outputDisabled ? QStringLiteral("成功")
                                    : QStringLiteral("失败或串口未打开")));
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
    PowerSupplyService *powerSupply = powerSupplyForSlot(item.slot);
    const bool outputDisabled = powerSupply != nullptr
        && powerSupply->disableOutput();
    emit logGenerated(
        QStringLiteral("卡槽%1任务").arg(item.slot + 1),
        QStringLiteral("任务=%1 | [流程失败] 电源准备失败：%2；输出关闭=%3")
            .arg(item.taskId)
            .arg(reason)
            .arg(outputDisabled ? QStringLiteral("成功")
                                : QStringLiteral("失败或串口未打开")));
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
        if (!m_command->requestTestStatus(slot, taskId, &errorText))
            emit errorOccurred(errorText);
        return;
    }

    if (m_pendingPowerItems.contains(slot)) {
        /* 只取消掉线卡槽的电源，不影响同一批次内其他卡槽继续准备和运行。 */
        PowerSupplyService *powerSupply = powerSupplyForSlot(slot);
        if (powerSupply != nullptr)
            powerSupply->cancelPreparation();
        failPendingPowerItem(slot, QStringLiteral("电源准备期间下位机断开连接"));
    }
    if (m_activeSweeps.contains(slot)) {
        /*
         * 下位机断连后固件自行安全收尾并中止任务，Qt主控扫描无法继续。
         * 此时批次不再会有指标产出，程控电源应随任务终止立即断开输出，
         * 不允许停留在扫描高压点等待下一次操作。
         */
        clearSweepForSlot(slot);
        PowerSupplyService *powerSupply = powerSupplyForSlot(slot);
        const bool outputDisabled = powerSupply != nullptr
            && powerSupply->disableOutput();
        emit statusChanged(
            QStringLiteral("工位 #%1 下位机断连，步进扫描已中止，电源输出关闭=%2")
                .arg(slot + 1)
                .arg(outputDisabled ? QStringLiteral("成功")
                                    : QStringLiteral("失败或串口未打开")));
    }
    /* 运行中的任务由MCU收到断线事件后安全收尾；Qt保留关联上下文等待重连状态。 */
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
    /* 模式1步进扫描由Qt主控：MCU接受任务后立即开始逐点驱动程控电源。 */
    if (accepted.profile.caseRule.mode == RelayCaseRule::Mode::StepUp)
        beginSweep(slot, taskId, accepted.profile.caseRule);
}

void RelayTestWorkflowService::handleTestStartRejected(
    int slot,
    quint32 taskId,
    quint8 result,
    const QString &reason)
{
    const PendingStartContext rejected = m_waitingStarts.take(taskId);
    if (!rejected.subTaskId.isEmpty()) {
        SubTaskRepo::markAborted(rejected.subTaskId);
        CalibTaskRepo::refreshSummary(rejected.calibTaskId);
    }
    PowerSupplyService *powerSupply = powerSupplyForSlot(slot);
    const bool outputDisabled = powerSupply != nullptr
        && powerSupply->disableOutput();
    emit logGenerated(
        QStringLiteral("卡槽%1任务").arg(slot + 1),
        QStringLiteral("任务=%1 | [流程失败] %2；程控电源输出关闭=%3")
            .arg(taskId)
            .arg(reason)
            .arg(outputDisabled ? QStringLiteral("成功")
                                : QStringLiteral("失败或串口未打开")));
    /* MCU拒绝或应答超时时统一恢复工作台，不让UI解释协议结果码。 */
    emit testStartFailed(slot, reason);
    emit statusChanged(
        QStringLiteral("工位 #%1 开始任务失败：%2（任务号=%3，结果=%4）")
            .arg(slot + 1)
            .arg(reason)
            .arg(taskId)
            .arg(result));
}

void RelayTestWorkflowService::handleStateChanged(
    int slot,
    const BacpRelayTestCodec::StateChanged &state)
{
    if (state.taskId == 0U && state.state == 0U) {
        /* MCU明确返回空闲：清理由断线遗留的原sub_task，禁止重新创建任务。 */
        for (auto it = m_activeTasks.begin(); it != m_activeTasks.end(); ++it) {
            if (it->slot != slot)
                continue;
            const ActiveTaskContext context = it.value();
            const quint32 staleTaskId = it.key();
            SubTaskRepo::markAborted(context.subTaskId);
            CalibTaskRepo::refreshSummary(context.calibTaskId);
            m_activeTasks.erase(it);
            clearSweepForSlot(slot);
            /* 断线遗留任务在重连确认终止后收尾，同样必须先收任务再断电源。 */
            PowerSupplyService *powerSupply = powerSupplyForSlot(slot);
            const bool outputDisabled = powerSupply != nullptr
                && powerSupply->disableOutput();
            emit testFinished(slot, false, 0, context.profile.requiredMetricMask);
            emit statusChanged(
                QStringLiteral("工位 #%1 重连后下位机为空闲，原任务%2已安全终止")
                    .arg(slot + 1).arg(staleTaskId));
            return;
        }
        emit statusChanged(QStringLiteral("工位 #%1 下位机空闲").arg(slot + 1));
        return;
    }
    const auto active = m_activeTasks.constFind(state.taskId);
    if (active == m_activeTasks.cend() || active->slot != slot) {
        emit logGenerated(QStringLiteral("试验状态"),
                          QStringLiteral("忽略未关联任务%1的状态事件")
                              .arg(state.taskId));
        return;
    }
    emit stateChanged(slot, state.state, state.stepOrder,
                      state.cycleIndex, state.progressPermille);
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
    const ActiveTaskContext context = active.value();
    const QList<MeasureRecord> records =
        MeasureRecordRepo::findBySubTask(context.subTaskId);
    quint16 failMetricMask = 0U;
    int passCycles = 0;
    int failCycles = 0;

    /* MCU的result=1只表示执行完成；每一轮仍须按任务冻结规则检查必测项与阈值。 */
    if (finished.result == 1U && finished.completedCycles > 0U) {
        for (int cycle = 1; cycle <= int(finished.completedCycles); ++cycle) {
            bool cyclePassed = true;
            for (const RelayMetricRule &rule : context.profile.metrics) {
                if (!rule.required)
                    continue;
                int matchingCount = 0;
                QSet<QString> channels;
                bool rulePassed = true;
                for (const MeasureRecord &record : records) {
                    if (record.cycleNo() != cycle
                        || record.templateLinkId() != rule.linkId) {
                        continue;
                    }
                    ++matchingCount;
                    if (!record.channel().isEmpty()
                        && record.channel() != QStringLiteral("ALL")) {
                        channels.insert(record.channel());
                    }
                    if (!record.valid() || record.outcome() != TestOutcome::Pass)
                        rulePassed = false;
                }

                int requiredCount = 1;
                if (rule.itemBit == 5 || (rule.itemBit >= 6 && rule.itemBit <= 11))
                    requiredCount = context.profile.contactGroups;
                const int actualCount = requiredCount > 1 ? channels.size() : matchingCount;
                if (actualCount < requiredCount || !rulePassed) {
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
        failCycles = qMax(1, int(finished.completedCycles));
        failMetricMask = context.profile.requiredMetricMask;
    }

    const bool passed = finished.result == 1U
        && failCycles == 0
        && passCycles == int(finished.completedCycles);
    if (!SubTaskRepo::markFinished(context.subTaskId,
                                   passed ? QStringLiteral("PASS")
                                          : QStringLiteral("FAIL"),
                                   passCycles, failCycles,
                                   int(failMetricMask))) {
        emit errorOccurred(QStringLiteral("任务%1最终判定写入数据库失败")
                               .arg(finished.taskId));
    }
    (void)CalibTaskRepo::refreshSummary(context.calibTaskId);
    emit testFinished(slot, passed, int(finished.completedCycles),
                      failMetricMask);
    m_activeTasks.erase(active);
    /* 任务已终结：无论正常收尾还是故障终止，本槽扫描状态机一并清理。 */
    clearSweepForSlot(slot);
    PowerSupplyService *powerSupply = powerSupplyForSlot(slot);
    const bool outputDisabled = powerSupply != nullptr
        && powerSupply->disableOutput();
    emit logGenerated(
        QStringLiteral("卡槽%1任务").arg(slot + 1),
        QStringLiteral("任务=%1 | [流程完成] Qt判定=%2，完成轮次=%3，失败位图=0x%4，电源输出关闭=%5")
            .arg(finished.taskId)
            .arg(passed ? QStringLiteral("通过") : QStringLiteral("不通过"))
            .arg(finished.completedCycles)
            .arg(failMetricMask, 4, 16, QLatin1Char('0'))
            .arg(outputDisabled ? QStringLiteral("成功")
                                : QStringLiteral("失败或串口未打开")));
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

    PowerSupplyService *powerSupply = powerSupplyForSlot(slot);
    const double targetVoltageV = double(request.targetVoltageMv) / 1000.0;
    if (powerSupply == nullptr
        || !powerSupply->prepareVoltage(targetVoltageV)) {
        m_powerRequests.remove(slot);
        QString errorText;
        (void)m_command->sendPowerApplied(
            slot, request.taskId, request.requestId,
            request.targetVoltageMv, 0, 0, &errorText);
        emit powerAppliedRequired(slot, request.taskId, request.requestId,
                                  request.targetVoltageMv, request.timeoutMs);
        emit statusChanged(
            QStringLiteral("工位 #%1 运行中电源请求启动失败：%2")
                .arg(slot + 1)
                .arg(errorText.isEmpty() ? QStringLiteral("电源服务不可用") : errorText));
        return;
    }

    emit powerAppliedRequired(slot, request.taskId, request.requestId,
                              request.targetVoltageMv, request.timeoutMs);
    emit statusChanged(
        QStringLiteral("工位 #%1 正在准备运行中电源 %2 V")
            .arg(slot + 1)
            .arg(targetVoltageV, 0, 'f', 3));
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
    m_powerRequests.erase(request);

    const qint32 actualVoltageMv = qint32(measuredVoltageV * 1000.0);
    QString errorText;
    if (!m_command->sendPowerApplied(slot, pending.taskId, pending.requestId,
                                     pending.targetVoltageMv,
                                     actualVoltageMv, 1, &errorText)) {
        emit statusChanged(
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

void RelayTestWorkflowService::beginSweep(int slot,
                                          quint32 taskId,
                                          const RelayCaseRule &caseRule)
{
    if (m_activeSweeps.contains(slot)) {
        emit logGenerated(
            QStringLiteral("卡槽%1任务").arg(slot + 1),
            QStringLiteral("任务=%1 | [步进扫描] 本槽已有扫描状态机，忽略重复启动")
                .arg(taskId));
        return;
    }

    /* 升压点表：start起按step递增，末点钳位到max，全程不因吸合提前停止。 */
    QList<qint32> points;
    const qint32 startMv = qMax<qint32>(0, caseRule.startVoltageMv);
    const qint32 maxMv = caseRule.maxVoltageMv;
    const qint32 stepMv = caseRule.stepVoltageMv;
    for (qint32 mv = startMv; mv < maxMv; mv += stepMv)
        points.append(mv);
    points.append(maxMv);

    SweepContext sweep;
    sweep.taskId = taskId;
    sweep.dwellMs = qMax<quint32>(1U, caseRule.stableTimeMs);
    sweep.ascentMv = points;
    m_activeSweeps.insert(slot, sweep);
    emit logGenerated(
        QStringLiteral("卡槽%1任务").arg(slot + 1),
        QStringLiteral("任务=%1 | [步进扫描] Qt主控开始：%2 -> %3 mV，步长=%4 mV，"
                       "共%5点；末点保持电压不变，等指标上送完成后才断电")
            .arg(taskId)
            .arg(startMv)
            .arg(maxMv)
            .arg(stepMv)
            .arg(points.size()));
    emit statusChanged(
        QStringLiteral("工位 #%1 步进扫描开始：%2~%3 mV / %4 mV × %5 点")
            .arg(slot + 1).arg(startMv).arg(maxMv).arg(stepMv).arg(points.size()));
    issueSweepPoint(slot);
}

void RelayTestWorkflowService::issueSweepPoint(int slot)
{
    auto sweep = m_activeSweeps.find(slot);
    if (sweep == m_activeSweeps.end())
        return;

    const double targetV =
        double(sweep->ascentMv.at(sweep->pointIndex)) / 1000.0;
    PowerSupplyService *powerSupply = powerSupplyForSlot(slot);
    if (powerSupply == nullptr || !powerSupply->prepareVoltage(targetV)) {
        abortSweep(slot, sweep->taskId,
                   QStringLiteral("步进扫描点%1 V电源启动失败")
                       .arg(targetV, 0, 'f', 3));
        return;
    }
}

void RelayTestWorkflowService::advanceSweepAfterDwell(int slot, quint32 dwellSerial)
{
    auto sweep = m_activeSweeps.find(slot);
    if (sweep == m_activeSweeps.end() || sweep->dwellSerial != dwellSerial)
        return;

    if (sweep->pointIndex + 1 < sweep->ascentMv.size()) {
        ++sweep->pointIndex;
        issueSweepPoint(slot);
        return;
    }

    /*
     * 升压全程结束：末点保持电压不变，发送序列结束通知；固件发布全部
     * 指标并TEST_FINISHED后，本服务才断开程控电源（见handleTestFinished）。
     */
    const quint32 taskId = sweep->taskId;
    const qint32 lastActualMv = sweep->lastActualMv;
    m_activeSweeps.erase(sweep);
    QString errorText;
    if (!m_command->sendStepSequenceEnd(slot, taskId, lastActualMv, &errorText)) {
        emit statusChanged(
            QStringLiteral("工位 #%1 扫描结束通知发送失败：%2")
                .arg(slot + 1).arg(errorText));
    }
    emit logGenerated(
        QStringLiteral("卡槽%1任务").arg(slot + 1),
        QStringLiteral("任务=%2 | [步进扫描] 升压全程完成（末点实测%3 mV），"
                       "保持电压等待固件指标上送，TEST_FINISHED后断电")
            .arg(taskId).arg(lastActualMv));
    emit statusChanged(
        QStringLiteral("工位 #%1 步进扫描完成，等待下位机指标发布")
            .arg(slot + 1));
}

void RelayTestWorkflowService::handleSweepPointReady(int slot,
                                                     double targetVoltageV,
                                                     double measuredVoltageV)
{
    auto sweep = m_activeSweeps.find(slot);
    if (sweep == m_activeSweeps.end())
        return;

    const double expectedV =
        double(sweep->ascentMv.at(sweep->pointIndex)) / 1000.0;
    if (qAbs(targetVoltageV - expectedV) > 0.001) {
        /* prepareVoltage每次重置目标，本状态机的到压事件必须匹配当前点。 */
        return;
    }

    sweep->lastActualMv = qint32(measuredVoltageV * 1000.0);
    emit logGenerated(
        QStringLiteral("电源握手"),
        QStringLiteral("工位#%1 任务=%2 [步进扫描] 第%3/%4点 目标=%5 V，实测=%6 V，"
                       "驻留%7 ms后推进")
            .arg(slot + 1)
            .arg(sweep->taskId)
            .arg(sweep->pointIndex + 1)
            .arg(sweep->ascentMv.size())
            .arg(targetVoltageV, 0, 'f', 3)
            .arg(measuredVoltageV, 0, 'f', 3)
            .arg(sweep->dwellMs));

    /* 驻留stable_time后推进；代号递增用于丢弃过期单发定时器回调。 */
    const quint32 dwellSerial = ++sweep->dwellSerial;
    const quint32 dwellMs = sweep->dwellMs;
    QTimer::singleShot(int(dwellMs), this, [this, slot, dwellSerial]() {
        advanceSweepAfterDwell(slot, dwellSerial);
    });
}

void RelayTestWorkflowService::handleSweepPointFailed(int slot, const QString &reason)
{
    const auto sweep = m_activeSweeps.constFind(slot);
    if (sweep == m_activeSweeps.cend())
        return;
    const quint32 taskId = sweep->taskId;
    abortSweep(slot, taskId, reason);
}

void RelayTestWorkflowService::abortSweep(int slot,
                                          quint32 taskId,
                                          const QString &reason)
{
    if (!m_activeSweeps.contains(slot))
        return;
    m_activeSweeps.remove(slot);
    PowerSupplyService *powerSupply = powerSupplyForSlot(slot);
    if (powerSupply != nullptr)
        powerSupply->cancelPreparation();
    QString errorText;
    (void)m_command->stopTest(slot, taskId, 1U, &errorText);
    emit logGenerated(
        QStringLiteral("卡槽%1任务").arg(slot + 1),
        QStringLiteral("任务=%2 | [步进扫描] 扫描中止：%3（已发送停止命令%4）")
            .arg(taskId)
            .arg(reason)
            .arg(errorText.isEmpty() ? QStringLiteral("成功") : errorText));
    emit statusChanged(
        QStringLiteral("工位 #%1 步进扫描中止：%2").arg(slot + 1).arg(reason));
}

void RelayTestWorkflowService::clearSweepForSlot(int slot)
{
    if (!m_activeSweeps.contains(slot))
        return;
    m_activeSweeps.remove(slot);
    PowerSupplyService *powerSupply = powerSupplyForSlot(slot);
    if (powerSupply != nullptr)
        powerSupply->cancelPreparation();
}
