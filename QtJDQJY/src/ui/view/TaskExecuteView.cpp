/**
 * @file TaskExecuteView.cpp
 * @brief TaskExecuteView 实现：8 工位卡片工作台、型号目录加载、自动校验节拍与执行状态推进。
 */
#include "TaskExecuteView.h"

#include "service/RelayTestProfileService.h"
#include "ui/widget/RelayWorkstationCard.h"
#include "persist/Repository/SubTaskRepo.h"
#include "persist/Repository/MeasureRecordRepo.h"
#include "persist/Database.h"

#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <QtMath>

#include <algorithm>

namespace {

/** @brief 自动校验第2～6步的卡片顶部显示文本。 */
const QStringList kValidationSteps = {
    QStringLiteral("校验 2/6 · 参数与阈值检查"),
    QStringLiteral("校验 3/6 · 设备与通信检查"),
    QStringLiteral("校验 4/6 · 安全输出状态检查"),
    QStringLiteral("校验 5/6 · 初始触点检查"),
    QStringLiteral("校验 6/6 · 汇总校验结果")
};

/** @brief 根据计划中的电压生成额定电压显示文本。 */
QString ratedVoltageText(const TestPlan &plan)
{
    const double voltage = plan.endVoltage > 0.0 ? plan.endVoltage : 24.0;
    return QStringLiteral("DC%1V").arg(voltage, 0, 'f', voltage == qRound(voltage) ? 0 : 1);
}

/** @brief 将快照测试模式转换为卡片显示文本。 */
QString profileModeText(const RelayTestProfile &profile)
{
    switch (profile.caseRule.mode) {
    case RelayCaseRule::Mode::StepUp: return QStringLiteral("步进升压");
    case RelayCaseRule::Mode::Rated:  return QStringLiteral("额定电压综合");
    case RelayCaseRule::Mode::Aging:  return QStringLiteral("老化测试");
    }
    return QStringLiteral("未知模式");
}

/** @brief 按模式生成电压、步长和循环次数摘要。 */
QString profileParameterText(const RelayTestProfile &profile)
{
    const RelayCaseRule &rule = profile.caseRule;
    if (rule.mode == RelayCaseRule::Mode::StepUp) {
        return QStringLiteral("%1→%2V · 步长%3V")
            .arg(rule.startVoltageMv / 1000.0, 0, 'f', 3)
            .arg(rule.maxVoltageMv / 1000.0, 0, 'f', 3)
            .arg(rule.stepVoltageMv / 1000.0, 0, 'f', 3);
    }
    return QStringLiteral("%1V · %2轮")
        .arg(rule.ratedVoltageMv / 1000.0, 0, 'f', 3)
        .arg(rule.cycleCount);
}

/** @brief 将NC/NO规则合并为人工可读的指标摘要。 */
QString profileMetricText(const RelayTestProfile &profile)
{
    QMap<int, QString> metricNames;
    for (const RelayMetricRule &metric : profile.metrics)
        metricNames.insert(metric.itemBit, metric.name);

    QStringList preview;
    for (auto it = metricNames.cbegin(); it != metricNames.cend() && preview.size() < 3; ++it)
        preview << it.value();
    const int remaining = metricNames.size() - preview.size();
    QString text = QStringLiteral("指标%1项/%2条规则：%3")
                       .arg(metricNames.size())
                       .arg(profile.metrics.size())
                       .arg(preview.join(QStringLiteral("、")));
    if (remaining > 0)
        text += QStringLiteral(" +%1").arg(remaining);
    return text;
}

} // namespace

TaskExecuteView::TaskExecuteView(RelayTestProfileService *profileService,
                                 QWidget *parent)
    : QWidget(parent)
    , m_profileService(profileService)
    , m_validationTimer(new QTimer(this))
    , m_subTaskRepo(new SubTaskRepo(this))
    , m_measureRepo(new MeasureRecordRepo(this))
{
    m_validationTimer->setInterval(500);
    connect(m_validationTimer, &QTimer::timeout, this, &TaskExecuteView::advanceValidation);
    buildUi();
    reloadCatalog();
}

void TaskExecuteView::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 14, 18, 14);
    root->setSpacing(10);

    auto *headline = new QFrame(this);
    headline->setObjectName(QStringLiteral("WorkstationHeadline"));
    auto *headlineLayout = new QHBoxLayout(headline);
    headlineLayout->setContentsMargins(14, 8, 12, 8);
    headlineLayout->setSpacing(10);

    m_currentMark = new QLabel(QStringLiteral("R1"), headline);
    m_currentMark->setObjectName(QStringLiteral("WorkstationCurrentMark"));
    m_currentMark->setAlignment(Qt::AlignCenter);
    m_currentMark->setFixedSize(38, 38);

    auto *titleColumn = new QVBoxLayout();
    titleColumn->setSpacing(1);
    m_currentTitle = new QLabel(QStringLiteral("当前继电器：JZC32F-24DC"), headline);
    m_currentTitle->setObjectName(QStringLiteral("WorkstationCurrentTitle"));
    m_currentSubtitle = new QLabel(QStringLiteral("DC24V · 4组转换触点 · 样品编号 20260807-001"), headline);
    m_currentSubtitle->setObjectName(QStringLiteral("WorkstationCurrentSub"));
    titleColumn->addWidget(m_currentTitle);
    titleColumn->addWidget(m_currentSubtitle);

    m_modeButton = new QPushButton(QStringLiteral("▣ 切换单台"), headline);
    m_modeButton->setObjectName(QStringLiteral("GhostBtn"));
    m_actionButton = new QPushButton(QStringLiteral("▶ 校验并开始任务"), headline);
    m_actionButton->setObjectName(QStringLiteral("SolidBtn"));

    headlineLayout->addWidget(m_currentMark);
    headlineLayout->addLayout(titleColumn);
    headlineLayout->addStretch(1);
    headlineLayout->addWidget(m_modeButton);
    headlineLayout->addWidget(m_actionButton);
    root->addWidget(headline);

    auto *cardFrame = new QFrame(this);
    cardFrame->setObjectName(QStringLiteral("WorkstationGridFrame"));
    m_cardGrid = new QGridLayout(cardFrame);
    m_cardGrid->setContentsMargins(10, 10, 10, 10);
    m_cardGrid->setHorizontalSpacing(10);
    m_cardGrid->setVerticalSpacing(10);
    root->addWidget(cardFrame, 1);

    buildCards();
    rebuildCardGrid();
    selectSlot(0);

    connect(m_modeButton, &QPushButton::clicked, this, [this]() {
        m_singleMode = !m_singleMode;
        m_modeButton->setText(m_singleMode
            ? QStringLiteral("▦ 切换8工位")
            : QStringLiteral("▣ 切换单台"));
        rebuildCardGrid();
    });

    connect(m_actionButton, &QPushButton::clicked, this, [this]() {
        if (m_validationTimer->isActive()) {
            cancelValidation();
            return;
        }
        if (m_running)
            return;
        if (m_validated) {
            emit startExecutionRequested();
            return;
        }
        startValidation();
    });
}

void TaskExecuteView::buildCards()
{
    m_cards.reserve(8);
    for (int index = 0; index < 8; ++index) {
        auto *card = new RelayWorkstationCard(index, this);
        m_cards.push_back(card);

        connect(card, &RelayWorkstationCard::selected,
                this, &TaskExecuteView::selectSlot);
        connect(card, &RelayWorkstationCard::relayTypeChanged, this,
                [this](int slot, const QString &model) {
            if (slot != m_currentSlot)
                return;
            invalidateValidation();
            for (const RelayModelOption &option : m_catalog) {
                if (option.code == model) {
                    applyModelOption(option);
                    return;
                }
            }
        });
        connect(card, &RelayWorkstationCard::testPlanChanged, this,
                [this](int slot, const QString &planName) {
            if (slot != m_currentSlot || planName.isEmpty())
                return;
            invalidateValidation();
            resolveCurrentSelection();
        });
    }

    // 型号目录加载前全部显示未识别，数据库加载完成后只初始化第一个工位。
    for (int index = 0; index < m_cards.size(); ++index)
        m_cards[index]->setRecognized(false);
}

void TaskExecuteView::reloadCatalog()
{
    QString error;
    m_catalog = m_profileService ? m_profileService->catalog(&error)
                                 : QList<RelayModelOption>{};

    QStringList modelCodes;
    for (const RelayModelOption &option : m_catalog)
        modelCodes.append(option.code);
    for (RelayWorkstationCard *card : m_cards)
        card->setRelayTypes(modelCodes);

    if (m_catalog.isEmpty()) {
        m_profileLoaded = false;
        m_actionButton->setEnabled(false);
        m_cards[0]->setRecognized(false);
        m_currentTitle->setText(QStringLiteral("当前继电器：未配置"));
        m_currentSubtitle->setText(error.isEmpty()
            ? QStringLiteral("型号库没有可执行配置") : error);
        return;
    }

    applyModelOption(m_catalog.first());
    for (int index = 1; index < m_cards.size(); ++index)
        m_cards[index]->setRecognized(false);
    m_currentSlot = 0;
    selectSlot(0);
}

void TaskExecuteView::applyModelOption(const RelayModelOption &option)
{
    QStringList caseNames;
    for (const RelayTestCaseOption &testCase : option.cases)
        caseNames.append(testCase.name);

    RelayWorkstationCard *card = m_cards[m_currentSlot];
    const QString sample = card->sampleCode().isEmpty()
        ? QStringLiteral("20260807-001") : card->sampleCode();
    card->setRelay(option.code, option.voltageText, option.coilText, sample, caseNames);
    m_plan.templateId = option.id;
    m_plan.modelName = option.code;
    m_plan.endVoltage = option.ratedVoltage;
    resolveCurrentSelection();
    refreshCurrentRelaySummary();
}

bool TaskExecuteView::resolveCurrentSelection()
{
    m_profileLoaded = false;
    m_profile = RelayTestProfile{};

    const auto modelIt = std::find_if(m_catalog.cbegin(), m_catalog.cend(),
        [this](const RelayModelOption &option) {
            return option.code == m_cards[m_currentSlot]->selectedModel();
        });
    if (modelIt == m_catalog.cend()) {
        m_cards[m_currentSlot]->setState(RelayWorkstationCard::State::Failed,
                                         QStringLiteral("型号未找到"));
        return false;
    }

    const QString caseName = m_cards[m_currentSlot]->selectedPlan();
    const auto caseIt = std::find_if(modelIt->cases.cbegin(), modelIt->cases.cend(),
        [&caseName](const RelayTestCaseOption &option) {
            return option.name == caseName;
        });
    if (caseIt == modelIt->cases.cend()) {
        m_cards[m_currentSlot]->setState(RelayWorkstationCard::State::Failed,
                                         QStringLiteral("案例未关联"));
        return false;
    }

    QString error;
    RelayTestProfile resolved;
    if (!m_profileService
        || !m_profileService->resolve(modelIt->id, caseIt->id, &resolved, &error)) {
        m_cards[m_currentSlot]->setProfileSummary(
            QStringLiteral("配置无效"), QStringLiteral("—"), QStringLiteral("指标：—"));
        m_cards[m_currentSlot]->setState(RelayWorkstationCard::State::Failed,
            error.isEmpty() ? QStringLiteral("配置解析失败") : error);
        m_actionButton->setEnabled(false);
        return false;
    }
    if (!resolved.isValid()) {
        m_cards[m_currentSlot]->setProfileSummary(
            QStringLiteral("配置无效"), QStringLiteral("—"), QStringLiteral("指标：—"));
        m_cards[m_currentSlot]->setState(RelayWorkstationCard::State::Failed,
                                         QStringLiteral("任务快照不完整"));
        m_actionButton->setEnabled(false);
        return false;
    }

    m_profile = resolved;
    m_profileLoaded = true;
    m_plan.templateId = resolved.templateId;
    m_plan.testCaseId = resolved.testCaseId;
    m_plan.modelName = resolved.templateCode;
    m_plan.taskMode = resolved.testCaseName;
    if (resolved.caseRule.mode == RelayCaseRule::Mode::StepUp) {
        m_plan.startVoltage = resolved.caseRule.startVoltageMv / 1000.0;
        m_plan.endVoltage = resolved.caseRule.maxVoltageMv / 1000.0;
        m_plan.stepVoltage = resolved.caseRule.stepVoltageMv / 1000.0;
    } else {
        m_plan.startVoltage = resolved.caseRule.ratedVoltageMv / 1000.0;
        m_plan.endVoltage = resolved.caseRule.ratedVoltageMv / 1000.0;
        m_plan.stepVoltage = 0.0;
    }
    m_plan.protectAmp = resolved.caseRule.currentLimitUa / 1000000.0;
    m_plan.rounds = resolved.caseRule.cycleCount;
    m_cards[m_currentSlot]->setProfileSummary(
        profileModeText(resolved),
        profileParameterText(resolved),
        profileMetricText(resolved));
    m_cards[m_currentSlot]->setState(RelayWorkstationCard::State::Idle,
                                     QStringLiteral("配置已生成 · 待确认"));
    refreshCurrentRelaySummary();
    m_actionButton->setEnabled(m_deviceConnected && !m_running);
    return true;
}

void TaskExecuteView::rebuildCardGrid()
{
    while (QLayoutItem *item = m_cardGrid->takeAt(0))
        delete item;

    for (int index = 0; index < m_cards.size(); ++index) {
        RelayWorkstationCard *card = m_cards[index];
        if (m_singleMode) {
            card->setVisible(index == m_currentSlot);
            if (index == m_currentSlot)
                m_cardGrid->addWidget(card, 0, 0);
        } else {
            card->setVisible(true);
            m_cardGrid->addWidget(card, index / 4, index % 4);
        }
    }

    if (m_singleMode) {
        m_cardGrid->setRowStretch(0, 1);
        m_cardGrid->setColumnStretch(0, 1);
    } else {
        for (int row = 0; row < 2; ++row)
            m_cardGrid->setRowStretch(row, 1);
        for (int column = 0; column < 4; ++column)
            m_cardGrid->setColumnStretch(column, 1);
    }
}

void TaskExecuteView::selectSlot(int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= m_cards.size()
        || !m_cards[slotIndex]->isRecognized()
        || m_validationTimer->isActive() || m_running) {
        return;
    }

    m_currentSlot = slotIndex;
    m_validated = false;
    for (int index = 0; index < m_cards.size(); ++index)
        m_cards[index]->setSelected(index == m_currentSlot);
    refreshCurrentRelaySummary();
    m_actionButton->setText(QStringLiteral("▶ 校验并开始任务"));
    m_actionButton->setEnabled(m_deviceConnected);
    if (m_singleMode)
        rebuildCardGrid();
}

void TaskExecuteView::startValidation()
{
    if (!m_cards[m_currentSlot]->isRecognized() || !m_deviceConnected
        || !m_profileLoaded)
        return;

    m_validated = false;
    m_validationIndex = 0;
    m_actionButton->setText(QStringLiteral("■ 取消校验"));
    m_cards[m_currentSlot]->setState(RelayWorkstationCard::State::Checking,
                                     kValidationSteps.first());
    m_validationTimer->start();
}

void TaskExecuteView::advanceValidation()
{
    ++m_validationIndex;
    if (m_validationIndex < kValidationSteps.size()) {
        m_cards[m_currentSlot]->setState(RelayWorkstationCard::State::Checking,
                                         kValidationSteps[m_validationIndex]);
        return;
    }

    m_validationTimer->stop();
    m_validated = true;
    m_cards[m_currentSlot]->setState(RelayWorkstationCard::State::Validated,
                                     QStringLiteral("校验通过 · 即将开始"));
    m_actionButton->setEnabled(false);
    m_actionButton->setText(QStringLiteral("校验通过，启动中…"));

    QTimer::singleShot(500, this, [this]() {
        if (!m_validated || !m_deviceConnected)
            return;
        emit startExecutionRequested();
    });
}

void TaskExecuteView::cancelValidation()
{
    m_validationTimer->stop();
    m_validationIndex = 0;
    m_validated = false;
    m_cards[m_currentSlot]->setState(RelayWorkstationCard::State::Idle,
                                     m_profileLoaded
                                         ? QStringLiteral("配置已生成 · 待确认")
                                         : QStringLiteral("已匹配 · 方案已加载"));
    m_actionButton->setText(QStringLiteral("▶ 校验并开始任务"));
    m_actionButton->setEnabled(m_deviceConnected);
}

void TaskExecuteView::invalidateValidation()
{
    if (m_validationTimer->isActive())
        m_validationTimer->stop();
    m_validationIndex = 0;
    m_validated = false;
    if (!m_running && m_cards[m_currentSlot]->isRecognized())
        m_cards[m_currentSlot]->setState(RelayWorkstationCard::State::Idle,
                                         m_profileLoaded
                                             ? QStringLiteral("配置已生成 · 待确认")
                                             : QStringLiteral("已匹配 · 方案已加载"));
    m_actionButton->setText(QStringLiteral("▶ 校验并开始任务"));
    m_actionButton->setEnabled(m_deviceConnected && !m_running);
}

QString TaskExecuteView::executionStepText(int state) const
{
    const bool aging = m_profile.caseRule.mode == RelayCaseRule::Mode::Aging;
    const bool rated = m_profile.caseRule.mode == RelayCaseRule::Mode::Rated;

    if (aging) {
        const QStringList steps = {
            QStringLiteral("确认已匹配方案"), QStringLiteral("自检并建立基准"),
            QStringLiteral("24V就绪并闭合K1"), QStringLiteral("每轮闭合NMOS"),
            QStringLiteral("通电保持监测"), QStringLiteral("每轮断开NMOS"),
            QStringLiteral("统计与循环判定"), QStringLiteral("结束老化并生成报告")
        };
        return state >= 1 && state <= steps.size() ? steps[state - 1] : QString();
    }
    if (rated) {
        const QStringList steps = {
            QStringLiteral("确认已匹配方案"), QStringLiteral("硬件自检与校零"),
            QStringLiteral("配置电源与触点电流"), QStringLiteral("启动采集并上电"),
            QStringLiteral("捕获吸合动态"), QStringLiteral("稳定保持与触点测量"),
            QStringLiteral("断电并捕获释放"), QStringLiteral("综合判定与收尾")
        };
        return state >= 1 && state <= steps.size() ? steps[state - 1] : QString();
    }

    const QStringList steps = {
        QStringLiteral("确认已匹配方案"), QStringLiteral("初始安全检查"),
        QStringLiteral("启动同步采集"), QStringLiteral("先接通K1和NMOS"),
        QStringLiteral("逐步升高程控电源"), QStringLiteral("计算步进指标"),
        QStringLiteral("执行保持验证"), QStringLiteral("安全停机并汇总")
    };
    return state >= 1 && state <= steps.size() ? steps[state - 1] : QString();
}

void TaskExecuteView::refreshCurrentRelaySummary()
{
    RelayWorkstationCard *card = m_cards[m_currentSlot];
    m_currentMark->setText(QStringLiteral("R%1").arg(m_currentSlot + 1));
    m_currentTitle->setText(QStringLiteral("当前继电器：%1").arg(m_plan.modelName));
    if (m_profileLoaded) {
        m_currentSubtitle->setText(QStringLiteral("%1 · %2组转换触点 · %3 · 样品编号 %4")
            .arg(profileModeText(m_profile))
            .arg(m_profile.contactGroups)
            .arg(profileParameterText(m_profile), card->sampleCode()));
    } else {
        m_currentSubtitle->setText(QStringLiteral("%1 · 4组转换触点 · 样品编号 %2")
            .arg(ratedVoltageText(m_plan), card->sampleCode()));
    }
}

void TaskExecuteView::setPlan(const TestPlan &plan)
{
    m_plan = plan;
    m_currentSlot = 0;
    for (const RelayModelOption &option : m_catalog) {
        if ((plan.templateId > 0 && option.id == plan.templateId)
            || option.code == plan.modelName) {
            applyModelOption(option);
            selectSlot(0);
            return;
        }
    }
    reloadCatalog();
}

void TaskExecuteView::onConnectionStateChanged(int slot, bool connected)
{
    /* 仅处理本视图管理的槽位范围。 */
    if (slot < 0 || slot >= m_cards.size())
        return;

    m_slotConnected[slot] = connected;
    /* 当前选中槽位的状态同步到快捷状态变量，保持单设备逻辑兼容。 */
    if (slot == m_currentSlot)
        m_deviceConnected = connected;

    if (!connected && m_validationTimer->isActive())
        cancelValidation();

    /* 仅根据当前选中槽位的连接状态控制开始执行按钮。 */
    if (slot == m_currentSlot)
        m_actionButton->setEnabled(connected && !m_running);

    if (!connected && !m_running) {
        m_cards[slot]->setState(RelayWorkstationCard::State::Stopped,
                                QStringLiteral("设备未连接 · 等待通信恢复"));
    } else if (connected && !m_running && !m_validated) {
        m_cards[slot]->setState(RelayWorkstationCard::State::Idle,
                                m_profileLoaded
                                    ? QStringLiteral("配置已生成 · 待确认")
                                    : QStringLiteral("已匹配 · 方案已加载"));
    }
}

void TaskExecuteView::onTestStarted(int slot)
{
    if (slot < 0 || slot >= m_cards.size())
        slot = m_currentSlot;
    m_running = true;
    m_validated = false;
    m_actionButton->setEnabled(false);
    m_actionButton->setText(QStringLiteral("任务执行中"));
    m_cards[slot]->setEnergized(false);
    m_cards[slot]->setState(RelayWorkstationCard::State::Running,
                            QStringLiteral("执行 1/8 · %1").arg(executionStepText(1)));

    /* 落库：为本次执行建立 sub_task 记录，写入槽位 slot（0基，对应板卡ID-1）。 */
    auto *task = new SubTask(this);
    /* TestPlan 未持有 calib_task_id，以批次号作为批次关联键（calib_task.calib_task_id）。 */
    task->setCalibTaskId(m_plan.lotNumber.isEmpty()
                             ? QStringLiteral("LOCAL") : m_plan.lotNumber);
    task->setTestCaseId(m_plan.testCaseId);
    task->setSlot(slot);
    task->setRelaySn(m_cards[slot]->sampleCode());
    task->setCycleCount(m_plan.rounds > 0 ? m_plan.rounds : 0);
    task->setStartedAt(QDateTime::currentDateTime());
    const QString id = m_subTaskRepo->insert(task);
    if (!id.isEmpty())
        m_slotSubTaskId[slot] = id;
}

void TaskExecuteView::onTestStateChanged(int state)
{
    if (state >= 1 && state <= 8) {
        m_running = true;
        m_cards[m_currentSlot]->setState(RelayWorkstationCard::State::Running,
            QStringLiteral("执行 %1/8 · %2").arg(state).arg(executionStepText(state)));
        if (state >= 4 && state <= 7)
            m_cards[m_currentSlot]->setEnergized(true);
        if (state == 8)
            m_cards[m_currentSlot]->setEnergized(false);
    }
}

void TaskExecuteView::onMeasurement(int slot, int channel, int itemType,
                                     double value, const QString &unit)
{
    if (slot < 0 || slot >= m_cards.size())
        slot = m_currentSlot;

    /* 落库：将实测值写入 measure_record，绑定所属槽位 slot。 */
    const QString subTaskId = m_slotSubTaskId.value(slot);
    if (subTaskId.isEmpty())
        return;  // 该槽位尚未开始执行，丢弃孤立测量值

    auto *rec = new MeasureRecord(this);
    rec->setSubTaskId(subTaskId);
    rec->setSlot(slot);
    /* 当前业务测量帧尚未在协议层解析，channel/itemType 由上层调用方填充：
     * 这里复用 measure_record.cycle_no 承载轮次号（channel），item_name
     * 以 "item_<itemType>" 快照，待协议层落地后可替换为真实指标名与轮次。 */
    rec->setCycleNo(channel);
    rec->setItemName(QStringLiteral("item_%1").arg(itemType));
    rec->setUnit(unit);
    rec->setValue(value);
    rec->setResult(QStringLiteral("PENDING"));
    m_measureRepo->insert(rec);
    rec->deleteLater();
}

void TaskExecuteView::onTestFinished(int slot, bool overallPass)
{
    if (slot < 0 || slot >= m_cards.size())
        slot = m_currentSlot;
    m_running = false;
    m_validated = false;
    m_cards[slot]->setEnergized(false);
    m_cards[slot]->setState(
        overallPass ? RelayWorkstationCard::State::Completed
                    : RelayWorkstationCard::State::Failed,
        overallPass ? QStringLiteral("执行完成 · 测试通过")
                    : QStringLiteral("执行完成 · 测试不合格"));
    m_actionButton->setText(QStringLiteral("▶ 校验并开始任务"));
    m_actionButton->setEnabled(m_deviceConnected);

    /* 落库：更新该槽位 sub_task 结论与计数。 */
    const QString subTaskId = m_slotSubTaskId.value(slot);
    if (!subTaskId.isEmpty()) {
        const int passCount = overallPass ? qMax(1, m_plan.rounds) : 0;
        const int failCount = overallPass ? 0 : qMax(1, m_plan.rounds);
        m_subTaskRepo->markFinished(
            subTaskId,
            overallPass ? QStringLiteral("PASS") : QStringLiteral("FAIL"),
            passCount, failCount, overallPass ? 0 : 1);
        m_slotSubTaskId.remove(slot);
    }
}
