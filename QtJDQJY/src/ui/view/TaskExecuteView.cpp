/**
 * @file TaskExecuteView.cpp
 * @brief 实验工作台实现：配置加载、启动前校验、任务启动和结果闭环。
 *
 * 阅读本文件时可按以下章节快速定位：
 * 1. “试验流程定义”：集中定义三种模式在卡片顶部显示的8个执行步骤；
 * 2. “界面构建”：只创建控件并连接具名操作方法；
 * 3. “任务配置准备”：从数据库型号、案例和指标生成工位执行快照；
 * 4. “启动前校验”：锁定配置并等待MCU综合校验应答；
 * 5. “执行反馈与持久化”：处理MCU开始/失败/完成反馈并维护任务记录。
 *
 * 重要边界：本类不编码BACP报文。startExecutionRequested()由MainWindow接收，
 * 再交给RelayTestCommandService完成协议编码和网络发送。
 */
#include "TaskExecuteView.h"

#include "model/SubTask.h"
#include "service/RelayTestProfileService.h"
#include "service/TaskMetricService.h"
#include "ui/view/TaskMetricDialog.h"
#include "ui/widget/RelayWorkstationCard.h"
#include "persist/Repository/SubTaskRepo.h"
#include "persist/Repository/CalibTaskRepo.h"
#include "model/CalibTask.h"
#include "util/WindowChrome.h"
#include <QDebug>

#include <QDateTime>
#include <QComboBox>
#include <QDialog>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMap>
#include <QPushButton>
#include <QScrollArea>
#include <QStringList>
#include <QVBoxLayout>

#include <utility>
#include <QtMath>

#include <algorithm>

namespace {

/*=============================================================================
 * 试验流程定义
 *
 * 三种试验都使用8个阶段。下位机上报执行阶段后，工作台按相同序号显示文本。
 * 修改试验流程时应先更新XML规则和协议定义，再同步这里的显示名称。
 *===========================================================================*/

/** @brief 步进升压试验：用于获得吸合电压、释放电压和保持电压。 */
const QStringList kStepUpExecutionSteps = {
    QStringLiteral("确认型号、案例与指标快照"),
    QStringLiteral("确认K0、NMOS断开并检查初始触点"),
    QStringLiteral("启动ADC/DMA与比较器同步采集"),
    QStringLiteral("闭合K0和NMOS，建立线圈供电回路"),
    QStringLiteral("程控电源按步长升压并捕获触点切换"),
    QStringLiteral("程控电源按步长降压并捕获触点复位"),
    QStringLiteral("计算吸合、释放和保持电压"),
    QStringLiteral("断开输出，汇总判定并保存结果")
};

/** @brief 额定电压综合试验：用于计算线圈、触点和动作时间指标。 */
const QStringList kRatedExecutionSteps = {
    QStringLiteral("确认型号、案例与指标快照"),
    QStringLiteral("确认K0、NMOS断开并完成硬件校零"),
    QStringLiteral("程控电源升至额定电压并确认稳定"),
    QStringLiteral("闭合K0和NMOS并记录线圈上电时刻"),
    QStringLiteral("捕获NC/NO切换、吸合时间和吸合回跳"),
    QStringLiteral("采集线圈电压、电流及4组触点电阻"),
    QStringLiteral("断开NMOS并捕获释放时间和释放回跳"),
    QStringLiteral("计算全部指标，断开输出并保存结果")
};

/** @brief 老化试验：额定电压保持不变，每轮循环闭合和断开NMOS。 */
const QStringList kAgingExecutionSteps = {
    QStringLiteral("确认型号、案例、指标和老化轮次"),
    QStringLiteral("确认K0、NMOS断开并建立首轮基准"),
    QStringLiteral("程控电源升至24V并闭合K0"),
    QStringLiteral("本轮闭合NMOS并记录线圈上电时刻"),
    QStringLiteral("计算本轮线圈、触点和吸合阶段指标"),
    QStringLiteral("本轮断开NMOS并记录线圈断电时刻"),
    QStringLiteral("计算释放指标并判断是否进入下一轮"),
    QStringLiteral("完成老化统计，断开K0并保存结果")
};

/**
 * @brief 将执行快照中的测试模式转换为中文名称。
 * @param profile 当前工位的完整执行快照。
 * @return “步进升压”“额定电压综合”或“老化测试”。
 */
QString profileModeText(const RelayTestProfile &profile)
{
    switch (profile.caseRule.mode) {
    case RelayCaseRule::Mode::StepUp: return QStringLiteral("步进升压");
    case RelayCaseRule::Mode::Rated:  return QStringLiteral("额定电压综合");
    case RelayCaseRule::Mode::Aging:  return QStringLiteral("老化测试");
    }
    return QStringLiteral("未知模式");
}

/**
 * @brief 按测试模式生成电压、步长、循环次数和轮询间隔摘要。
 * @param profile 当前工位的完整执行快照。
 * @return 供工位卡片显示的参数摘要。
 */
QString profileParameterText(const RelayTestProfile &profile)
{
    const RelayCaseRule &rule = profile.caseRule;
    if (rule.mode == RelayCaseRule::Mode::StepUp) {
        return QStringLiteral("%1→%2V · 步长%3V")
            .arg(rule.startVoltageMv / 1000.0, 0, 'f', 3)
            .arg(rule.maxVoltageMv / 1000.0, 0, 'f', 3)
            .arg(rule.stepVoltageMv / 1000.0, 0, 'f', 3);
    }
    if (rule.mode == RelayCaseRule::Mode::Aging) {
        return QStringLiteral("%1V · %2轮 · 间隔%3ms")
            .arg(rule.ratedVoltageMv / 1000.0, 0, 'f', 3)
            .arg(rule.cycleCount)
            .arg(rule.cycleDelayMs);
    }
    return QStringLiteral("%1V · %2轮")
        .arg(rule.ratedVoltageMv / 1000.0, 0, 'f', 3)
        .arg(rule.cycleCount);
}

/**
 * @brief 将NC/NO测试规则合并为不重复的指标摘要。
 * @param profile 当前工位的完整执行快照。
 * @return 指标数量、规则数量和前三项指标名称。
 */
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

/*=============================================================================
 * 对象初始化与工位数据访问
 *===========================================================================*/

/**
 * @brief 构造实验工作台并加载初始型号目录。
 * @param profileService 型号、案例和指标配置服务，不转移所有权。
 * @param parent Qt父窗口指针。
 */
TaskExecuteView::TaskExecuteView(RelayTestProfileService *profileService,
                                 TaskMetricService *metricService,
                                 QWidget *parent)
    : QWidget(parent)
    , m_profileService(profileService)
    , m_metricService(metricService)
{
    buildUi();
    reloadCatalog();
}

/**
 * @brief 获取指定工位已经解析完成的测试配置快照。
 * @param slot 零基工位编号，合法范围为0～7。
 * @return 工位合法时返回对应快照；否则返回静态空快照。
 */
const RelayTestProfile &TaskExecuteView::profileForSlot(int slot) const
{
    static const RelayTestProfile emptyProfile;
    return slot >= 0 && slot < m_slotContexts.size()
               ? m_slotContexts.at(slot).profile
               : emptyProfile;
}

/**
 * @brief 获取当前选中工位的可写运行上下文。
 * @return 当前工位的配置、校验和执行状态集合。
 */
TaskExecuteView::SlotExecutionContext &TaskExecuteView::currentContext()
{
    return m_slotContexts[m_currentSlot];
}

/**
 * @brief 获取当前选中工位的只读运行上下文。
 * @return 当前工位的只读状态集合。
 */
const TaskExecuteView::SlotExecutionContext &TaskExecuteView::currentContext() const
{
    return m_slotContexts.at(m_currentSlot);
}

/*=============================================================================
 * 界面构建
 *===========================================================================*/

/**
 * @brief 构建实验工作台标题区、工位网格和统一操作按钮。
 *
 * 本方法只负责创建控件及连接信号，不读取数据库，也不执行试验业务。
 */
void TaskExecuteView::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("WorkbenchPageScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    auto *page = new QWidget(scroll);
    page->setObjectName(QStringLiteral("WorkbenchPage"));
    page->setMinimumWidth(1180);
    auto *pageLayout = new QVBoxLayout(page);
    pageLayout->setContentsMargins(18, 14, 18, 14);
    pageLayout->setSpacing(10);

    auto *headline = new QFrame(page);
    headline->setObjectName(QStringLiteral("WorkstationHeadline"));
    auto *headlineLayout = new QHBoxLayout(headline);
    headlineLayout->setContentsMargins(14, 8, 12, 8);
    headlineLayout->setSpacing(10);

    m_currentMark = new QLabel(QStringLiteral("R"), headline);
    m_currentMark->setObjectName(QStringLiteral("WorkstationCurrentMark"));
    m_currentMark->setAlignment(Qt::AlignCenter);
    m_currentMark->setFixedSize(38, 38);

    auto *titleColumn = new QVBoxLayout();
    titleColumn->setSpacing(1);
    m_currentTitle = new QLabel(QStringLiteral("实验工作台"), headline);
    m_currentTitle->setObjectName(QStringLiteral("WorkstationCurrentTitle"));
    m_currentSubtitle = new QLabel(QStringLiteral("8工位继电器校验任务总览"), headline);
    m_currentSubtitle->setObjectName(QStringLiteral("WorkstationCurrentSub"));
    titleColumn->addWidget(m_currentTitle);
    titleColumn->addWidget(m_currentSubtitle);

    m_modeButton = new QPushButton(QStringLiteral("▣ 切换单台"), headline);
    m_modeButton->setObjectName(QStringLiteral("GhostBtn"));
    m_actionButton = new QPushButton(QStringLiteral("▶ 开启任务"), headline);
    m_actionButton->setObjectName(QStringLiteral("SolidBtn"));

    headlineLayout->addWidget(m_currentMark);
    headlineLayout->addLayout(titleColumn);
    headlineLayout->addStretch(1);
    headlineLayout->addWidget(m_modeButton);
    headlineLayout->addWidget(m_actionButton);
    pageLayout->addWidget(headline);

    auto *cardFrame = new QFrame(page);
    cardFrame->setObjectName(QStringLiteral("WorkstationGridFrame"));
    m_cardGrid = new QGridLayout(cardFrame);
    m_cardGrid->setContentsMargins(10, 10, 10, 10);
    m_cardGrid->setHorizontalSpacing(10);
    m_cardGrid->setVerticalSpacing(10);
    pageLayout->addWidget(cardFrame, 1);
    scroll->setWidget(page);
    root->addWidget(scroll, 1);

    buildCards();
    rebuildCardGrid();
    selectSlot(0);

    connect(m_modeButton, &QPushButton::clicked,
            this, &TaskExecuteView::handleModeButtonClicked);
    connect(m_actionButton, &QPushButton::clicked,
            this, &TaskExecuteView::handleActionButtonClicked);
}

/**
 * @brief 创建8张继电器工位卡片并连接工位交互信号。
 */
void TaskExecuteView::buildCards()
{
    m_cards.reserve(8);
    for (int index = 0; index < 8; ++index) {
        auto *card = new RelayWorkstationCard(index, this);
        m_cards.push_back(card);

        connect(card, &RelayWorkstationCard::selected,
                this, [this](int slot) {
            /* 卡片点击先切换当前工位，再打开该工位的任务指标详情。 */
            selectSlot(slot);
            showTaskMetrics(slot);
        });
        connect(card, &RelayWorkstationCard::relayTypeChanged,
                this, &TaskExecuteView::handleRelayTypeChanged);
        connect(card, &RelayWorkstationCard::testPlanChanged,
                this, &TaskExecuteView::handleTestPlanChanged);
        connect(card, &RelayWorkstationCard::configurationRequested,
                this, &TaskExecuteView::showSlotConfiguration);
    }

    // 型号目录加载前全部显示未识别，数据库加载完成后只初始化第一个工位。
    for (int index = 0; index < m_cards.size(); ++index)
        m_cards[index]->setRecognized(false);
}

/**
 * @brief 在“单台铺满”和“8工位并列”两种显示模式之间切换。
 */
void TaskExecuteView::handleModeButtonClicked()
{
    m_singleMode = !m_singleMode;
    m_modeButton->setText(m_singleMode
        ? QStringLiteral("▦ 切换8工位")
        : QStringLiteral("▣ 切换单台"));
    rebuildCardGrid();
}

/**
 * @brief 处理统一的“开始任务”按钮操作。
 *
 * 调用顺序为：未校验时启动校验；校验中再次点击则取消；校验通过后
 * 发出startExecutionRequested()，由主窗口负责下发BACP开始命令。
 */
void TaskExecuteView::handleActionButtonClicked()
{
    /* [任务步骤01] 已进入综合校验/启动等待后禁止重复提交。 */
    if (currentContext().startPending || currentContext().running) {
        return;
    }

    /* [任务步骤02] 没有满足条件的参与卡槽时禁止建立空批次。 */
    if (participatingSlots().isEmpty())
        return;

    /* [任务步骤03] 单台模式校验当前卡槽，8工位模式统一校验全部可用卡槽。 */
    startValidation();
}

/**
 * @brief 计算本次点击“开始任务”时应该进入同一批次的卡槽集合。
 * @return 单台模式只包含当前卡槽；8工位模式包含全部已识别、在线且配置有效的空闲卡槽。
 */
QList<int> TaskExecuteView::participatingSlots() const
{
    QList<int> slotIndices;
    const int first = m_singleMode ? m_currentSlot : 0;
    const int last = m_singleMode ? m_currentSlot + 1 : m_slotContexts.size();
    for (int slot = first; slot < last; ++slot) {
        const SlotExecutionContext &context = m_slotContexts.at(slot);
        if (m_cards.at(slot)->isRecognized() && context.connected
            && context.profileLoaded && !context.running && !context.startPending) {
            slotIndices.append(slot);
        }
    }
    return slotIndices;
}

/**
 * @brief 处理继电器型号选择变化并重新加载其关联案例。
 * @param slot 发生变化的零基工位编号。
 * @param modelCode 数据库继电器型号编码。
 */
void TaskExecuteView::handleRelayTypeChanged(int slot, const QString &modelCode)
{
    const SlotExecutionContext &context = currentContext();
    if (slot != m_currentSlot || context.startPending || context.running) {
        return;
    }

    invalidateValidation();
    const auto optionIt = std::find_if(
        m_catalog.cbegin(), m_catalog.cend(),
        [&modelCode](const RelayModelOption &option) {
            return option.code == modelCode;
        });
    if (optionIt != m_catalog.cend())
        applyModelOption(*optionIt);
}

/**
 * @brief 处理测试案例选择变化并重新生成执行快照。
 * @param slot 发生变化的零基工位编号。
 * @param caseName 用户选中的测试案例名称。
 */
void TaskExecuteView::handleTestPlanChanged(int slot, const QString &caseName)
{
    const SlotExecutionContext &context = currentContext();
    if (slot != m_currentSlot || caseName.isEmpty()
        || context.startPending || context.running) {
        return;
    }

    invalidateValidation();
    resolveCurrentSelection();
}

/*=============================================================================
 * 任务配置准备：数据库目录 -> 型号/案例选择 -> 工位执行快照
 *===========================================================================*/

/**
 * @brief 从数据库重新加载所有启用的继电器型号及其关联案例。
 *
 * 加载完成后只自动识别第一个工位，其余工位保持“未识别”占位状态。
 */
void TaskExecuteView::reloadCatalog()
{
    QStringList previousModels;
    QStringList previousCases;
    QList<bool> recognized;
    for (RelayWorkstationCard *card : std::as_const(m_cards)) {
        previousModels.append(card->selectedModel());
        previousCases.append(card->selectedPlan());
        recognized.append(card->isRecognized());
    }
    const int previousCurrentSlot = m_currentSlot;

    QString error;
    m_catalog = m_profileService ? m_profileService->catalog(&error)
                                 : QList<RelayModelOption>{};

    QStringList modelCodes;
    for (const RelayModelOption &option : m_catalog)
        modelCodes.append(option.code);
    for (RelayWorkstationCard *card : m_cards)
        card->setRelayTypes(modelCodes);


    if (m_catalog.isEmpty()) {
        currentContext().profileLoaded = false;
        m_actionButton->setEnabled(false);
        m_cards[0]->setRecognized(false);
        m_currentTitle->setText(QStringLiteral("未配置"));
        m_currentSubtitle->setText(error.isEmpty()
            ? QStringLiteral("型号库中没有启用的继电器型号") : error);
        return;
    }

    const bool hadRecognizedCard = std::any_of(recognized.cbegin(), recognized.cend(),
                                               [](bool value) { return value; });
    if (!hadRecognizedCard) {
        m_currentSlot = 0;
        applyModelOption(m_catalog.first());
        for (int index = 1; index < m_cards.size(); ++index)
            m_cards[index]->setRecognized(false);
        selectSlot(0);
        return;
    }

    for (int index = 0; index < m_cards.size(); ++index) {
        if (!recognized.value(index))
            continue;
        SlotExecutionContext &context = m_slotContexts[index];
        if (context.running || context.startPending) {
            continue;
        }
        context.subTaskId.clear();
        m_currentSlot = index;
        const QString preferredModel = previousModels.value(index);
        auto modelIt = std::find_if(m_catalog.cbegin(), m_catalog.cend(),
            [&preferredModel](const RelayModelOption &option) {
                return option.code == preferredModel;
            });
        if (modelIt == m_catalog.cend())
            modelIt = m_catalog.cbegin();
        applyModelOption(*modelIt);
        m_cards[index]->setSelectedPlan(previousCases.value(index));
        resolveCurrentSelection();
    }
    m_currentSlot = qBound(0, previousCurrentSlot, m_cards.size() - 1);
    selectSlot(m_currentSlot);
}

/**
 * @brief 将型号目录项应用到当前工位并选择默认关联案例。
 * @param option 数据库返回的型号及案例目录项。
 */
void TaskExecuteView::applyModelOption(const RelayModelOption &option)
{
    QStringList caseNames;
    for (const RelayTestCaseOption &testCase : option.cases)
        caseNames.append(testCase.name);

    RelayWorkstationCard *card = m_cards[m_currentSlot];
    const QString sample = card->sampleCode().isEmpty()
        ? QStringLiteral("20260807-001") : card->sampleCode();
    card->setRelay(option.code, option.voltageText, option.coilText,
                   option.contactGroups, sample, caseNames);
    SlotExecutionContext &context = currentContext();
    context.plan = TestPlan{};
    context.plan.templateId = option.id;
    context.plan.modelName = option.code;
    context.plan.endVoltage = option.ratedVoltage;
    resolveCurrentSelection();
    refreshCurrentRelaySummary();
}

/**
 * @brief 解析当前型号、案例和指标，生成不可变的工位执行快照。
 * @return 配置完整且符合规则时返回true，否则在卡片顶部显示失败原因。
 */
bool TaskExecuteView::resolveCurrentSelection()
{
    SlotExecutionContext &context = currentContext();
    context.profileLoaded = false;
    context.profile = RelayTestProfile{};

    const auto modelIt = std::find_if(m_catalog.cbegin(), m_catalog.cend(),
        [this](const RelayModelOption &option) {
            return option.code == m_cards[m_currentSlot]->selectedModel();
        });
    if (modelIt == m_catalog.cend()) {
        m_cards[m_currentSlot]->setProfileSummary(
            QStringLiteral("型号选择无效"),
            QStringLiteral("请重新从型号库选择型号"),
            QStringLiteral("指标：—"));
        m_cards[m_currentSlot]->setState(RelayWorkstationCard::State::Failed,
                                         QStringLiteral("配置失败"));
        refreshActionButton();
        return false;
    }

    if (modelIt->cases.isEmpty()) {
        m_cards[m_currentSlot]->setProfileSummary(
            QStringLiteral("未关联测试案例"),
            QStringLiteral("请在型号管理中为该型号关联启用案例"),
            QStringLiteral("指标：—"));
        m_cards[m_currentSlot]->setState(RelayWorkstationCard::State::Failed,
                                         QStringLiteral("配置待完善"));
        refreshActionButton();
        return false;
    }

    const QString caseName = m_cards[m_currentSlot]->selectedPlan();
    const auto caseIt = std::find_if(modelIt->cases.cbegin(), modelIt->cases.cend(),
        [&caseName](const RelayTestCaseOption &option) {
            return option.name == caseName;
        });
    if (caseIt == modelIt->cases.cend()) {
        m_cards[m_currentSlot]->setProfileSummary(
            QStringLiteral("案例选择无效"),
            QStringLiteral("请重新选择该型号关联的测试案例"),
            QStringLiteral("指标：—"));
        m_cards[m_currentSlot]->setState(RelayWorkstationCard::State::Failed,
                                         QStringLiteral("配置失败"));
        refreshActionButton();
        return false;
    }

    QString error;
    RelayTestProfile resolved;
    if (!m_profileService
        || !m_profileService->resolve(modelIt->id, caseIt->id, &resolved, &error)) {
        const QString detail = error.trimmed().isEmpty()
            ? QStringLiteral("配置解析失败，未返回详细原因") : error.trimmed();
        qWarning().noquote() << QStringLiteral("[实验工作台] 型号=%1 案例=%2 配置无效：%3")
                                   .arg(modelIt->code, caseIt->name, detail);
        m_cards[m_currentSlot]->setProfileSummary(
            QStringLiteral("配置无效"), detail, QStringLiteral("指标：—"));
        m_cards[m_currentSlot]->setState(RelayWorkstationCard::State::Failed,
                                         QStringLiteral("配置失败"));
        m_actionButton->setEnabled(false);
        return false;
    }
    if (!resolved.isValid()) {
        m_cards[m_currentSlot]->setProfileSummary(
            QStringLiteral("配置无效"), QStringLiteral("—"), QStringLiteral("指标：—"));
        m_cards[m_currentSlot]->setState(RelayWorkstationCard::State::Failed,
                                         QStringLiteral("配置失败"));
        m_actionButton->setEnabled(false);
        return false;
    }

    context.profile = resolved;
    context.profileLoaded = true;
    context.plan.calibTaskId.clear();
    context.plan.templateId = resolved.templateId;
    context.plan.testCaseId = resolved.testCaseId;
    context.plan.modelName = resolved.templateCode;
    context.plan.taskMode = resolved.testCaseName;
    if (resolved.caseRule.mode == RelayCaseRule::Mode::StepUp) {
        context.plan.startVoltage = resolved.caseRule.startVoltageMv / 1000.0;
        context.plan.endVoltage = resolved.caseRule.maxVoltageMv / 1000.0;
        context.plan.stepVoltage = resolved.caseRule.stepVoltageMv / 1000.0;
    } else {
        context.plan.startVoltage = resolved.caseRule.ratedVoltageMv / 1000.0;
        context.plan.endVoltage = resolved.caseRule.ratedVoltageMv / 1000.0;
        context.plan.stepVoltage = 0.0;
    }
    context.plan.protectAmp = resolved.caseRule.currentLimitUa / 1000000.0;
    context.plan.rounds = resolved.caseRule.cycleCount;
    m_cards[m_currentSlot]->setProfileSummary(
        profileModeText(resolved),
        profileParameterText(resolved),
        profileMetricText(resolved));
    m_cards[m_currentSlot]->setState(RelayWorkstationCard::State::Idle,
                                     QStringLiteral("待校验"));
    refreshCurrentRelaySummary();
    refreshActionButton();
    return true;
}

/*=============================================================================
 * 工位选择与页面状态刷新
 *===========================================================================*/

/**
 * @brief 根据当前显示模式重新排列8张工位卡片。
 */
void TaskExecuteView::rebuildCardGrid()
{
    while (QLayoutItem *item = m_cardGrid->takeAt(0))
        delete item;

    /* QGridLayout会保留上一次8工位模式的伸缩因子；切换前必须归零，
     * 否则单工位卡片只占原四列中的一列，内部触点图会被压成窄条。 */
    for (int row = 0; row < 2; ++row)
        m_cardGrid->setRowStretch(row, 0);
    for (int column = 0; column < 4; ++column)
        m_cardGrid->setColumnStretch(column, 0);

    for (int index = 0; index < m_cards.size(); ++index) {
        RelayWorkstationCard *card = m_cards[index];
        card->setExpanded(m_singleMode && index == m_currentSlot);
        if (m_singleMode) {
            card->setVisible(index == m_currentSlot);
            if (index == m_currentSlot)
                m_cardGrid->addWidget(card, 0, 0, 1, 4);
        } else {
            card->setVisible(true);
            m_cardGrid->addWidget(card, index / 4, index % 4);
        }
    }

    if (m_singleMode) {
        m_cardGrid->setRowStretch(0, 1);
        for (int column = 0; column < 4; ++column)
            m_cardGrid->setColumnStretch(column, 1);
    } else {
        for (int row = 0; row < 2; ++row)
            m_cardGrid->setRowStretch(row, 1);
        for (int column = 0; column < 4; ++column)
            m_cardGrid->setColumnStretch(column, 1);
    }
}

/**
 * @brief 选择一个已识别工位并刷新标题与操作按钮。
 * @param slotIndex 目标零基工位编号。
 */
void TaskExecuteView::selectSlot(int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= m_cards.size()
        || !m_cards[slotIndex]->isRecognized()) {
        return;
    }

    m_currentSlot = slotIndex;
    for (int index = 0; index < m_cards.size(); ++index)
        m_cards[index]->setSelected(index == m_currentSlot);
    refreshCurrentRelaySummary();
    refreshActionButton();
    if (m_singleMode)
        rebuildCardGrid();
}

/**
 * @brief 打开有数据任务的工位详情窗口（未开始任务不展示）。
 * @param slotIndex 目标零基工位编号。
 *
 * 工位尚未开始任务（无子任务记录）时点击仅选中工位、不弹窗；任务开始后
 * 每500 ms刷新已落库结果，结束后保留完整历史。弹框不解析协议，也不改变
 * 试验执行状态。非模态常驻：不阻塞主界面，可同时观察卡片进度。
 */
void TaskExecuteView::showTaskMetrics(int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= m_slotContexts.size()
        || !m_cards[slotIndex]->isRecognized()) {
        return;
    }

    const SlotExecutionContext &context = m_slotContexts.at(slotIndex);
    /* 未开始任务时不弹窗（仅选中工位）；任务开始、有数据上传后再展示。 */
    if (context.subTaskId.isEmpty())
        return;

    /* 同一工位重复点击只置顶既有窗口，避免叠出多个弹框。 */
    if (TaskMetricDialog *existing = m_metricDialogs.value(slotIndex)) {
        existing->raise();
        existing->activateWindow();
        return;
    }
    auto *dialog = new TaskMetricDialog(m_metricService,
                                        context.subTaskId,
                                        context.running,
                                        this);
    m_metricDialogs.insert(slotIndex, dialog);
    connect(dialog, &QObject::destroyed, this, [this, slotIndex]() {
        m_metricDialogs.remove(slotIndex);
    });
    dialog->show();
}

void TaskExecuteView::showSlotConfiguration(int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= m_slotContexts.size()
        || !m_cards.at(slotIndex)->isRecognized()) {
        return;
    }
    const SlotExecutionContext &lockedContext = m_slotContexts.at(slotIndex);
    if (lockedContext.running || lockedContext.startPending
        || !lockedContext.lastReportSubTaskId.isEmpty()) {
        return;
    }

    selectSlot(slotIndex);
    RelayWorkstationCard *card = m_cards.at(slotIndex);
    QWidget *owner = window();
    QDialog dialog(owner);
    dialog.setObjectName(QStringLiteral("SlotConfigOverlay"));
    dialog.setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    dialog.setAttribute(Qt::WA_TranslucentBackground);
    dialog.setModal(true);
    if (owner != nullptr) {
        const int dialogWidth = qMin(560, qMax(480, owner->width() - 40));
        const int dialogHeight = qMin(680, qMax(560, owner->height() - 60));
        dialog.resize(dialogWidth, dialogHeight);
        dialog.move(owner->frameGeometry().center()
                    - QPoint(dialogWidth / 2, dialogHeight / 2));
    } else {
        dialog.resize(560, 680);
    }

    auto *root = new QVBoxLayout(&dialog);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    /* 与任务详情共用同一标题栏结构、样式和拖动交互。 */
    auto *titleBar = new QFrame(&dialog);
    titleBar->setObjectName(QStringLiteral("TaskDialogTitleBar"));
    titleBar->setFixedHeight(42);
    auto *titleBarLayout = new QHBoxLayout(titleBar);
    titleBarLayout->setContentsMargins(16, 0, 10, 0);
    titleBarLayout->setSpacing(8);
    auto *title = new QLabel(QStringLiteral("配置工位 #%1").arg(slotIndex + 1), titleBar);
    title->setObjectName(QStringLiteral("TaskDialogWindowTitle"));
    auto *titleClose = new QPushButton(QStringLiteral("×"), titleBar);
    titleClose->setObjectName(QStringLiteral("TaskDialogTitleClose"));
    titleClose->setFixedSize(30, 30);
    titleClose->setToolTip(QStringLiteral("关闭"));
    titleClose->setAccessibleName(QStringLiteral("关闭型号与案例配置"));
    connect(titleClose, &QPushButton::clicked, &dialog, &QDialog::reject);
    titleBarLayout->addWidget(title);
    titleBarLayout->addStretch(1);
    titleBarLayout->addWidget(titleClose);
    WindowChrome::enableWindowDrag(&dialog, titleBar);
    root->addWidget(titleBar);

    auto *configScroll = new QScrollArea(&dialog);
    configScroll->setObjectName(QStringLiteral("SlotConfigScroll"));
    configScroll->setWidgetResizable(true);
    configScroll->setFrameShape(QFrame::NoFrame);
    configScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *configPage = new QWidget(configScroll);
    auto *configPageLayout = new QVBoxLayout(configPage);
    configPageLayout->setContentsMargins(0, 0, 0, 0);
    auto *panel = new QFrame(configPage);
    panel->setObjectName(QStringLiteral("SlotConfigPanel"));
    panel->setMinimumWidth(460);
    auto *panelLayout = new QVBoxLayout(panel);
    panelLayout->setContentsMargins(20, 20, 20, 20);
    panelLayout->setSpacing(0);

    auto *modelLabel = new QLabel(QStringLiteral("继电器型号"), panel);
    modelLabel->setObjectName(QStringLiteral("SlotConfigFieldLabel"));
    auto *modelCombo = new QComboBox(panel);
    modelCombo->setObjectName(QStringLiteral("SlotConfigModel"));
    auto *caseLabel = new QLabel(QStringLiteral("测试案例"), panel);
    caseLabel->setObjectName(QStringLiteral("SlotConfigFieldLabel"));
    auto *caseCombo = new QComboBox(panel);
    caseCombo->setObjectName(QStringLiteral("SlotConfigCase"));
    for (const RelayModelOption &option : std::as_const(m_catalog))
        modelCombo->addItem(QStringLiteral("%1 · %2").arg(option.code, option.modelName), option.id);
    const int currentModel = std::max(0, modelCombo->findData(currentContext().profile.templateId));
    modelCombo->setCurrentIndex(currentModel);

    auto *preview = new QFrame(panel);
    preview->setObjectName(QStringLiteral("SlotConfigPreview"));
    auto *previewLayout = new QVBoxLayout(preview);
    previewLayout->setContentsMargins(12, 10, 12, 10);
    previewLayout->setSpacing(2);
    const auto previewRow = [preview, previewLayout](const QString &caption) {
        auto *row = new QHBoxLayout();
        row->setSpacing(18);
        auto *name = new QLabel(caption, preview);
        name->setObjectName(QStringLiteral("SlotConfigPreviewCaption"));
        auto *value = new QLabel(QStringLiteral("—"), preview);
        value->setObjectName(QStringLiteral("SlotConfigPreviewValue"));
        value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        row->addWidget(name);
        row->addStretch(1);
        row->addWidget(value);
        previewLayout->addLayout(row);
        return value;
    };
    QLabel *ratedValue = previewRow(QStringLiteral("额定参数"));
    QLabel *powerValue = previewRow(QStringLiteral("线圈功率"));
    QLabel *resistanceValue = previewRow(QStringLiteral("线圈阻抗"));
    QLabel *executionValue = previewRow(QStringLiteral("执行方式"));
    auto *metricsValue = new QLabel(preview);
    metricsValue->setObjectName(QStringLiteral("SlotConfigMetricSummary"));
    metricsValue->setWordWrap(true);
    previewLayout->addWidget(metricsValue);

    const auto updatePreview = [this, modelCombo, caseCombo, ratedValue, powerValue,
                                resistanceValue, executionValue, metricsValue]() {
        const int modelId = modelCombo->currentData().toInt();
        const auto modelIt = std::find_if(m_catalog.cbegin(), m_catalog.cend(),
            [modelId](const RelayModelOption &option) { return option.id == modelId; });
        if (modelIt == m_catalog.cend())
            return;
        const int caseId = caseCombo->currentData().toInt();
        RelayTestProfile profile;
        QString ignoredError;
        m_profileService->resolve(modelId, caseId, &profile, &ignoredError);
        const auto ratedText = [&profile](int bit, const QString &fallback) {
            const auto it = std::find_if(profile.metrics.cbegin(), profile.metrics.cend(),
                [bit](const RelayMetricRule &rule) { return rule.itemBit == bit; });
            if (it == profile.metrics.cend())
                return fallback;
            if (it->hasMin && it->hasMax)
                return QStringLiteral("%1～%2 %3").arg(it->minValue, 0, 'g', 6)
                    .arg(it->maxValue, 0, 'g', 6).arg(it->unit);
            if (it->hasMax)
                return QStringLiteral("≤ %1 %2").arg(it->maxValue, 0, 'g', 6).arg(it->unit);
            if (it->hasMin)
                return QStringLiteral("≥ %1 %2").arg(it->minValue, 0, 'g', 6).arg(it->unit);
            return fallback;
        };
        ratedValue->setText(QStringLiteral("%1 · %2组转换触点")
                                .arg(modelIt->voltageText)
                                .arg(modelIt->contactGroups));
        powerValue->setText(ratedText(0, QStringLiteral("—")));
        resistanceValue->setText(ratedText(
            1, modelIt->coilText.isEmpty() ? QStringLiteral("—") : modelIt->coilText));
        executionValue->setText(QStringLiteral("%1 · %2")
                                    .arg(profileModeText(profile),
                                         profileParameterText(profile)));
        metricsValue->setText(profileMetricText(profile));
    };
    const auto refreshCases = [this, modelCombo, caseCombo, card, updatePreview]() {
        const int modelId = modelCombo->currentData().toInt();
        const auto modelIt = std::find_if(m_catalog.cbegin(), m_catalog.cend(),
            [modelId](const RelayModelOption &option) { return option.id == modelId; });
        if (modelIt == m_catalog.cend())
            return;
        const QString previous = caseCombo->currentData().toString();
        const QSignalBlocker blocker(caseCombo);
        caseCombo->clear();
        for (const RelayTestCaseOption &testCase : modelIt->cases)
            caseCombo->addItem(testCase.name, QString::number(testCase.id));
        int caseIndex = caseCombo->findText(card->selectedPlan());
        if (caseIndex < 0 && !previous.isEmpty())
            caseIndex = caseCombo->findData(previous);
        caseCombo->setCurrentIndex(qMax(0, caseIndex));
        updatePreview();
    };
    connect(modelCombo, &QComboBox::currentIndexChanged, &dialog,
            [refreshCases](int) { refreshCases(); });
    connect(caseCombo, &QComboBox::currentIndexChanged, &dialog,
            [updatePreview](int) { updatePreview(); });
    refreshCases();

    auto *actions = new QHBoxLayout();
    actions->setSpacing(10);
    actions->addStretch(1);
    auto *cancel = new QPushButton(QStringLiteral("取消"), panel);
    cancel->setObjectName(QStringLiteral("SlotConfigCancel"));
    cancel->setMinimumWidth(90);
    auto *save = new QPushButton(QStringLiteral("保存"), panel);
    save->setObjectName(QStringLiteral("SlotConfigSave"));
    save->setMinimumWidth(90);
    save->setEnabled(caseCombo->count() > 0);
    connect(modelCombo, &QComboBox::currentIndexChanged, save,
            [save, caseCombo](int) { save->setEnabled(caseCombo->count() > 0); });
    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    connect(save, &QPushButton::clicked, &dialog, &QDialog::accept);
    actions->addWidget(cancel);
    actions->addWidget(save);

    panelLayout->addWidget(modelLabel);
    panelLayout->addSpacing(6);
    panelLayout->addWidget(modelCombo);
    panelLayout->addSpacing(14);
    panelLayout->addWidget(caseLabel);
    panelLayout->addSpacing(6);
    panelLayout->addWidget(caseCombo);
    panelLayout->addSpacing(16);
    panelLayout->addWidget(preview);
    panelLayout->addSpacing(18);
    panelLayout->addLayout(actions);
    configPageLayout->addWidget(panel, 1);
    configScroll->setWidget(configPage);
    root->addWidget(configScroll, 1);

    if (dialog.exec() != QDialog::Accepted || caseCombo->currentText().isEmpty())
        return;
    const QString selectedModel = m_catalog.at(modelCombo->currentIndex()).code;
    handleRelayTypeChanged(slotIndex, selectedModel);
    m_cards.at(slotIndex)->setSelectedPlan(caseCombo->currentText());
    handleTestPlanChanged(slotIndex, caseCombo->currentText());
}

/*=============================================================================
 * 启动前校验：开始按钮 -> 锁定快照 -> 请求业务层执行协议综合校验
 *===========================================================================*/

/**
 * @brief 锁定参与卡槽并请求执行配置、计划和硬件综合校验。
 *
 * 仅当工位已识别、嵌入式在线、配置快照有效且任务未运行时允许启动。
 * 实际推进由RelayTestCommandService收到VALIDATE_CONFIG_ACK后完成；界面不
 * 使用定时器伪造校验通过，也不直接处理协议字段。
 */
void TaskExecuteView::startValidation()
{
    /* [校验步骤01] 固化本次批次卡槽，校验期间不再受用户切换卡片影响。 */
    m_validationSlots = participatingSlots();
    if (m_validationSlots.isEmpty())
        return;

    /* [校验步骤02] 同时锁定全部参与卡槽的型号和案例，保证批次快照不变。 */
    for (int slot : std::as_const(m_validationSlots)) {
        SlotExecutionContext &context = m_slotContexts[slot];
        m_cards[slot]->setSelectionEnabled(false);
        context.validated = false;
        context.startPending = true;
        context.validationIndex = 1;
        m_cards[slot]->setState(RelayWorkstationCard::State::Checking,
                                QStringLiteral("校验中"));
    }

    /* [校验步骤03] 业务层依次执行电源预置、配置、计划、综合校验及启动。 */
    m_actionButton->setEnabled(false);
    m_actionButton->setText(QStringLiteral("等待下位机确认…"));
    /* [校验步骤04] 一次信号提交整个批次，业务层只创建一条calib_task。 */
    emit startExecutionRequested(m_validationSlots);
    m_validationSlots.clear();
}

/**
 * @brief 当型号或案例变化时使既有校验结果失效。
 */
void TaskExecuteView::invalidateValidation()
{
    SlotExecutionContext &context = currentContext();
    context.validationIndex = 0;
    context.validated = false;
    context.startPending = false;
    /* 型号或案例已经变化，旧任务ID和指标记录不得继续显示为当前配置结果。 */
    if (!context.running) {
        context.protocolTaskId = 0U;
        context.subTaskId.clear();
        context.plan.calibTaskId.clear();
    }
    if (!context.running)
        m_cards[m_currentSlot]->setSelectionEnabled(true);
    if (!context.running && m_cards[m_currentSlot]->isRecognized())
        m_cards[m_currentSlot]->setState(RelayWorkstationCard::State::Idle,
                                         QStringLiteral("待校验"));
    refreshActionButton();
}

/*=============================================================================
 * 试验步骤与工作台显示
 *===========================================================================*/

/**
 * @brief 获取指定试验模式和阶段对应的卡片显示文本。
 * @param slot 零基工位编号。
 * @param state MCU执行阶段，合法范围为1～8。
 * @return 阶段合法时返回步骤说明，否则返回空字符串。
 */
QString TaskExecuteView::executionStepText(int slot, int state) const
{
    if (slot < 0 || slot >= m_slotContexts.size())
        return QString();

    const RelayTestProfile &profile = m_slotContexts.at(slot).profile;
    const QStringList *steps = &kStepUpExecutionSteps;
    switch (profile.caseRule.mode) {
    case RelayCaseRule::Mode::Rated:
        steps = &kRatedExecutionSteps;
        break;
    case RelayCaseRule::Mode::Aging:
        steps = &kAgingExecutionSteps;
        break;
    case RelayCaseRule::Mode::StepUp:
        break;
    }

    return state >= 1 && state <= steps->size()
               ? steps->at(state - 1)
               : QString();
}

/**
 * @brief 刷新标题栏中的当前工位、型号、模式和参数摘要。
 */
void TaskExecuteView::refreshCurrentRelaySummary()
{
    /* 页面标题与UIv3原型保持固定，当前工位信息由卡片自身展示。 */
    m_currentMark->setText(QStringLiteral("R"));
    m_currentTitle->setText(QStringLiteral("实验工作台"));
    m_currentSubtitle->setText(QStringLiteral("8工位继电器校验任务总览"));
}

/**
 * @brief 根据连接、配置、校验和运行状态刷新统一操作按钮。
 */
void TaskExecuteView::refreshActionButton()
{
    const SlotExecutionContext &context = currentContext();
    if (context.running) {
        m_actionButton->setText(QStringLiteral("执行中"));
        m_actionButton->setEnabled(false);
        return;
    }
    if (context.startPending) {
        m_actionButton->setText(QStringLiteral("等待下位机确认…"));
        m_actionButton->setEnabled(false);
        return;
    }
    if (context.validated) {
        m_actionButton->setText(QStringLiteral("▶ 开启任务"));
    } else {
        m_actionButton->setText(QStringLiteral("▶ 开启任务"));
    }
    m_actionButton->setEnabled(context.connected && context.profileLoaded);
}

/*=============================================================================
 * 执行反馈与持久化：连接状态 -> 开始应答 -> 完成结果
 *===========================================================================*/

/**
 * @brief 处理指定嵌入式工位的连接状态变化。
 * @param slot 零基工位编号。
 * @param connected true表示已连接，false表示连接断开。
 */
void TaskExecuteView::onConnectionStateChanged(int slot, bool connected)
{
    /* 仅处理本视图管理的槽位范围。 */
    if (slot < 0 || slot >= m_cards.size()) {
        qDebug().noquote()
            << QStringLiteral("[TaskExec] onConnectionStateChanged slot=%1 越界(cards=%2) 忽略")
                   .arg(slot).arg(m_cards.size());
        return;
    }

    qDebug().noquote()
        << QStringLiteral("[TaskExec] onConnectionStateChanged slot=%1 boardId=%2 connected=%3")
               .arg(slot).arg(slot + 1).arg(connected ? QStringLiteral("true") : QStringLiteral("false"));

    SlotExecutionContext &context = m_slotContexts[slot];
    context.connected = connected;

    /* 驱动卡片头部连接指示灯（绿/灰）和边框发光。 */
    m_cards[slot]->setConnected(connected);

    /* 仅根据当前选中槽位的连接状态控制开始执行按钮。 */
    if (slot == m_currentSlot)
        refreshActionButton();

    if (!connected && context.running) {
        /* 运行上下文必须保留，重连后由GET_TEST_STATUS重新关联原sub_task。 */
        m_cards[slot]->setState(RelayWorkstationCard::State::Running,
                                QStringLiteral("连接中断，等待恢复"));
    } else if (!connected) {
        context.validated = false;
        context.startPending = false;
        m_cards[slot]->setSelectionEnabled(context.lastReportSubTaskId.isEmpty());
        m_cards[slot]->setState(RelayWorkstationCard::State::Stopped,
                                QStringLiteral("未连接"));
    } else if (connected && !context.running && !context.validated) {
        m_cards[slot]->setSelectionEnabled(context.lastReportSubTaskId.isEmpty());
        m_cards[slot]->setState(RelayWorkstationCard::State::Idle,
                                QStringLiteral("待校验"));
    }
}

/**
 * @brief 处理MCU接受开始命令的应答，并建立主任务和子任务记录。
 * @param slot 零基工位编号。
 * @param protocolTaskId BACP任务流水号。
 */
void TaskExecuteView::onTestStarted(int slot,
                                    quint32 protocolTaskId,
                                    const QString &calibTaskId,
                                    const QString &subTaskId)
{
    if (slot < 0 || slot >= m_cards.size())
        slot = m_currentSlot;
    SlotExecutionContext &context = m_slotContexts[slot];
    /* 关闭上一任务遗留的详情弹窗，避免继续展示过期子任务数据。 */
    if (TaskMetricDialog *stale = m_metricDialogs.value(slot))
        stale->close();
    context.running = true;
    context.validated = false;
    context.startPending = false;
    context.protocolTaskId = protocolTaskId;
    context.plan.calibTaskId = calibTaskId;
    context.subTaskId = subTaskId;
    context.lastReportSubTaskId = subTaskId;
    m_cards[slot]->setSelectionEnabled(false);
    if (slot == m_currentSlot)
        refreshActionButton();
    m_cards[slot]->setEnergized(false);
    m_cards[slot]->setState(RelayWorkstationCard::State::Running,
                            QStringLiteral("任务执行中"));

    /* 数据库任务由流程服务在MCU接受后以事务方式唯一创建，UI仅保存其ID。 */
}

/**
 * @brief 处理开始命令发送失败、MCU拒绝或应答超时。
 * @param slot 零基工位编号。
 * @param reason 可直接显示给用户的失败原因。
 */
void TaskExecuteView::onTestStartFailed(int slot, const QString &reason)
{
    /* 详细失败原因由MainWindow状态栏展示，卡片顶部只显示简短状态。 */
    Q_UNUSED(reason);

    if (slot < 0 || slot >= m_cards.size())
        slot = m_currentSlot;

    SlotExecutionContext &context = m_slotContexts[slot];
    context.running = false;
    context.validated = false;
    context.startPending = false;
    /* 保留已完成任务号和subTaskId，供用户点击卡片追溯本次指标明细。 */
    m_cards[slot]->setSelectionEnabled(true);
    m_cards[slot]->setState(
        RelayWorkstationCard::State::Failed,
        QStringLiteral("启动失败"));
    if (slot == m_currentSlot)
        refreshActionButton();
}

/**
 * @brief 展示业务服务已经完成数据库判定后的任务结果。
 * @param slot 零基工位编号。
 * @param passed true表示整体合格，false表示不合格。
 * @param completedCycles 实际完成的循环次数。
 * @param failMetricMask 不合格测试指标位掩码。
 */
void TaskExecuteView::onTestFinished(int slot,
                                     bool passed,
                                     int completedCycles,
                                     quint16 failMetricMask)
{
    if (slot < 0 || slot >= m_slotContexts.size())
        return;

    SlotExecutionContext &context = m_slotContexts[slot];

    /* 由失败指标位掩码统计超限项并给出指标名提示，便于不打开弹框也能定位。 */
    QStringList failNames;
    for (const RelayMetricRule &rule : context.profile.metrics) {
        if (rule.itemBit >= 0 && rule.itemBit < 16
            && (failMetricMask & quint16(1U << rule.itemBit)) != 0U
            && !failNames.contains(rule.name)) {
            failNames.append(rule.name);
        }
    }

    context.running = false;
    context.validated = false;
    context.startPending = false;
    /* 保留已完成任务号和subTaskId，供用户点击卡片追溯本次指标明细。 */
    m_cards[slot]->setSelectionEnabled(false);
    m_cards[slot]->setState(passed ? RelayWorkstationCard::State::Completed
                                   : RelayWorkstationCard::State::Failed,
                            passed
                                ? QStringLiteral("完成·%1轮·全部通过").arg(completedCycles)
                                : QStringLiteral("完成·%1轮·%2项超限")
                                      .arg(completedCycles)
                                      .arg(failNames.size()));
    m_cards[slot]->setToolTip(failNames.isEmpty()
                                  ? QStringLiteral("本次任务无超限指标")
                                  : QStringLiteral("超限指标：%1")
                                        .arg(failNames.join(QStringLiteral("、"))));
    if (slot == m_currentSlot)
        refreshActionButton();
}

void TaskExecuteView::onStateChanged(int slot,
                                     quint8 state,
                                     quint8 stepOrder,
                                     quint16 cycleIndex,
                                     quint16 progressPermille)
{
    if (slot < 0 || slot >= m_cards.size())
        return;

    /* 已打开的任务详情窗口同步刷新执行流程页高亮与实时进度。 */
    if (TaskMetricDialog *dialog = m_metricDialogs.value(slot))
        dialog->updateLiveState(state, stepOrder, cycleIndex, progressPermille);

    SlotExecutionContext &context = m_slotContexts[slot];
    if (!context.running && state >= 1U && state <= 8U)
        return;

    if (state == 9U) {
        m_cards[slot]->setState(RelayWorkstationCard::State::Validated,
                                QStringLiteral("已完成"));
    } else if (state == 10U) {
        m_cards[slot]->setState(RelayWorkstationCard::State::Failed,
                                QStringLiteral("故障告警"));
    } else if (state >= 1U && state <= 8U) {
        const QString step = executionStepText(slot, state);
        m_cards[slot]->setState(
            RelayWorkstationCard::State::Running,
            step.isEmpty() ? QStringLiteral("执行中 · 第%1轮").arg(qMax<quint16>(1U, cycleIndex))
                           : step);
    }
}
