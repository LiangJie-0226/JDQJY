/**
 * @file TaskMetricDialog.cpp
 * @brief 工位任务详情弹框实现：每轮一张卡片，线圈指标置顶、触点表格在下。
 */
#include "TaskMetricDialog.h"

#include "model/MeasureRecord.h"
#include "service/TaskMetricService.h"
#include "util/WindowChrome.h"

#include <QDialogButtonBox>
#include <QFrame>
#include <QGuiApplication>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QShowEvent>
#include <QSizePolicy>
#include <QTableWidget>
#include <QTimer>
#include <QWindow>
#include <QVBoxLayout>

#include <algorithm>

namespace {

/** @brief 单轮触点表列定义：时间列顺序与固件日志一致。 */
enum RoundColumn
{
    RoundContactColumn = 0,
    RoundNcColumn,
    RoundNoColumn,
    RoundPickupBreakColumn,   ///< 吸合断开(bit9)
    RoundPickupColumn,        ///< 吸合时间(bit6)
    RoundPickupBounceColumn,  ///< 吸合回跳(bit8)
    RoundReleaseBreakColumn,  ///< 释放断开(bit10)
    RoundReleaseColumn,       ///< 释放时间(bit7)
    RoundReleaseBounceColumn, ///< 释放回跳(bit11)
    RoundColumnCount
};

/** @brief 单轮触点表的时间列对应的指标位（列枚举一一对应）。 */
const int kRoundTimeBits[] = {9, 6, 8, 10, 7, 11};

/** @brief 返回指标的标准计算方式；数据库备注可在其前面补充业务说明。 */
QString metricFormula(int itemBit)
{
    switch (itemBit) {
    case 0:  return QStringLiteral("计算：P = U线圈 × I线圈");
    case 1:  return QStringLiteral("计算：R = U线圈 ÷ I线圈");
    case 2:  return QStringLiteral("计算：触点吸合瞬间记录线圈电压");
    case 3:  return QStringLiteral("计算：保持电压=吸合电压到释放电压的区间（直接取值）");
    case 4:  return QStringLiteral("计算：触点释放瞬间记录线圈电压");
    case 5:  return QStringLiteral("计算：R触点 = U触点 ÷ I恒流源");
    case 6:  return QStringLiteral("计算：目标触点稳定闭合时刻 - 线圈上电时刻");
    case 7:  return QStringLiteral("计算：目标触点稳定闭合时刻 - 线圈断电时刻");
    case 8:  return QStringLiteral("计算：吸合最终稳定时刻 - 首次闭合时刻");
    case 9:  return QStringLiteral("计算：原触点首次可靠断开时刻 - 线圈上电时刻");
    case 10: return QStringLiteral("计算：原触点首次可靠断开时刻 - 线圈断电时刻");
    case 11: return QStringLiteral("计算：释放最终稳定时刻 - 首次闭合时刻");
    default: return QStringLiteral("计算：由MCU按指标定义计算");
    }
}

/**
 * @brief 按指标类型把故障位图解码为中文说明。
 *
 * 线圈类（功率/阻抗）与接触/时间类使用两套位语义，见
 * docs/协议/继电器测试指标计算说明.md §4.3 与 §13。
 */
QString decodeFaultFlags(quint32 flags, int itemBit)
{
    if (flags == 0U)
        return QStringLiteral("无");
    QStringList texts;
    const auto addBit = [&texts, flags](int bit, const QString &text) {
        if ((flags & (1U << bit)) != 0U)
            texts.append(text);
    };
    if (itemBit <= 1) {
        addBit(0, QStringLiteral("线圈疑似开路(U≥5V且I≤1mA)"));
        addBit(1, QStringLiteral("线圈疑似短路(I≥10mA且R≤1Ω)"));
        addBit(2, QStringLiteral("线圈过流(I≥2A)"));
        addBit(3, QStringLiteral("ADC饱和(预留)"));
        addBit(8, QStringLiteral("本轮无线圈有效样本"));
    } else {
        addBit(0, QStringLiteral("ADS1278无有效帧"));
        addBit(1, QStringLiteral("触点测试电流不足"));
        addBit(2, QStringLiteral("触点换算失败/负电阻/接近满量程"));
        addBit(3, QStringLiteral("比较器边沿队列溢出"));
        addBit(4, QStringLiteral("动作开始前触点初态错误"));
        addBit(5, QStringLiteral("窗口末端未稳定闭合"));
        addBit(6, QStringLiteral("动作顺序异常(目标先闭合、源后断开)"));
        addBit(7, QStringLiteral("比较器捕获模块不可用"));
    }
    if (texts.isEmpty())
        return QStringLiteral("0x%1（含未定义位）").arg(flags, 0, 16);
    return texts.join(QStringLiteral("；"));
}

/** @brief 按当前型号规则生成上下限文字。 */
QString ruleRangeText(const RelayMetricRule &rule)
{
    if (rule.hasMin && rule.hasMax) {
        return QStringLiteral("%1 ～ %2 %3")
            .arg(rule.minValue, 0, 'f', 3)
            .arg(rule.maxValue, 0, 'f', 3)
            .arg(rule.unit);
    }
    if (rule.hasMin)
        return QStringLiteral("≥ %1 %2").arg(rule.minValue, 0, 'f', 3).arg(rule.unit);
    if (rule.hasMax)
        return QStringLiteral("≤ %1 %2").arg(rule.maxValue, 0, 'f', 3).arg(rule.unit);
    return QStringLiteral("仅记录，不限范围");
}

/** @brief 将规则压缩为适合表头和额定参考的短文本。 */
QString compactRuleText(const RelayMetricRule &rule)
{
    const QString unit = rule.unit.trimmed();
    if (rule.hasMin && rule.hasMax) {
        return QStringLiteral("%1～%2 %3")
            .arg(rule.minValue, 0, 'g', 6)
            .arg(rule.maxValue, 0, 'g', 6)
            .arg(unit).trimmed();
    }
    if (rule.hasMax)
        return QStringLiteral("< %1 %2").arg(rule.maxValue, 0, 'g', 6).arg(unit).trimmed();
    if (rule.hasMin)
        return QStringLiteral("> %1 %2").arg(rule.minValue, 0, 'g', 6).arg(unit).trimmed();
    return QStringLiteral("仅记录");
}

/** @brief 将判定枚举转换为界面文本。 */
QString outcomeText(const MeasureRecord *record)
{
    if (record == nullptr)
        return QStringLiteral("等待");
    switch (record->outcome()) {
    case TestOutcome::Pass: return QStringLiteral("通过");
    case TestOutcome::Fail: return QStringLiteral("不通过");
    case TestOutcome::Pending: return QStringLiteral("仅记录");
    }
    return QStringLiteral("仅记录");
}

/** @brief 返回判定状态对应的工业界面颜色。 */
QColor outcomeColor(const MeasureRecord *record)
{
    if (record == nullptr)
        return QColor(QStringLiteral("#8ea6c7"));
    if (record->outcome() == TestOutcome::Pass)
        return QColor(QStringLiteral("#46d69a"));
    if (record->outcome() == TestOutcome::Fail)
        return QColor(QStringLiteral("#ff6474"));
    return QColor(QStringLiteral("#f0b84b"));
}

/** @brief 创建不可编辑的表格单元格。 */
QTableWidgetItem *makeItem(const QString &text, const QColor &color = QColor())
{
    auto *item = new QTableWidgetItem(text);
    item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    if (color.isValid())
        item->setForeground(color);
    item->setToolTip(text);
    return item;
}

/**
 * @brief 生成数据单元格：无记录灰色“—”，无效橙色，正常按判定着色；
 *        单元格提示包含数值、单位、判定与故障位解释。
 */
QTableWidgetItem *matrixCell(const MeasureRecord *record,
                             const QString &unit,
                             int itemBit)
{
    if (record == nullptr)
        return makeItem(QStringLiteral("—"), QColor(QStringLiteral("#8ea6c7")));
    if (!record->valid())
        return makeItem(QStringLiteral("无效"), QColor(QStringLiteral("#f0b84b")));
    const QString value = QStringLiteral("%1 %2")
                              .arg(record->value(), 0, 'f', 3)
                              .arg(unit).trimmed();
    auto *item = makeItem(value, outcomeColor(record));
    QStringList tips;
    tips.append(value);
    tips.append(QStringLiteral("判定：%1").arg(outcomeText(record)));
    tips.append(QStringLiteral("公式：%1").arg(metricFormula(itemBit)));
    if (record->faultFlags() != 0U)
        tips.append(QStringLiteral("故障：0x%1（%2）")
                        .arg(record->faultFlags(), 0, 16)
                        .arg(decodeFaultFlags(record->faultFlags(), itemBit)));
    item->setToolTip(tips.join(QStringLiteral("\n")));
    return item;
}

/** @brief 返回指定指标位在配置快照中的第一条规则。 */
const RelayMetricRule *ruleForItemBit(const RelayTestProfile &profile, int itemBit)
{
    for (const RelayMetricRule &rule : profile.metrics) {
        if (rule.itemBit == itemBit)
            return &rule;
    }
    return nullptr;
}

/** @brief 返回用例绑定的线圈类规则（bit0~4且通道为空），按指标位升序。 */
QList<const RelayMetricRule *> coilRules(const RelayTestProfile &profile)
{
    QList<const RelayMetricRule *> rules;
    for (const RelayMetricRule &rule : profile.metrics) {
        /* 时间类规则通道也为空，必须按指标位排除，避免混入线圈区。 */
        if (rule.channel.trimmed().isEmpty() && rule.itemBit >= 0 && rule.itemBit <= 4)
            rules.append(&rule);
    }
    std::sort(rules.begin(), rules.end(),
              [](const RelayMetricRule *a, const RelayMetricRule *b) {
                  return a->itemBit < b->itemBit;
              });
    return rules;
}

/** @brief 生成表头项：名称和执行时阈值，悬停给出完整规则。 */
QTableWidgetItem *headerItem(const RelayMetricRule &rule)
{
    auto *item = new QTableWidgetItem(
        QStringLiteral("%1\n（%2）").arg(rule.name, compactRuleText(rule)));
    item->setToolTip(QStringLiteral("%1\n判定规则：%2，%3")
                         .arg(metricFormula(rule.itemBit),
                              rule.required ? QStringLiteral("必测")
                                            : QStringLiteral("选测"),
                              ruleRangeText(rule)));
    return item;
}

/** @brief 为只读指标表统一设置交互与无滚动展示策略。 */
void configureTable(QTableWidget *table)
{
    table->setAlternatingRowColors(false);
    table->setSelectionMode(QAbstractItemView::NoSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->verticalHeader()->setVisible(false);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(RoundContactColumn, QHeaderView::Fixed);
    table->horizontalHeader()->setSectionResizeMode(RoundNcColumn, QHeaderView::Fixed);
    table->horizontalHeader()->setSectionResizeMode(RoundNoColumn, QHeaderView::Fixed);
    table->setColumnWidth(RoundContactColumn, 68);
    table->setColumnWidth(RoundNcColumn, 96);
    table->setColumnWidth(RoundNoColumn, 96);
    table->horizontalHeader()->setFixedHeight(50);
    table->verticalHeader()->setMinimumSectionSize(38);
    table->verticalHeader()->setDefaultSectionSize(38);
    table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    table->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    table->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

/** @brief 创建与HTML原型一致的“名称/标准 + 大号实测值”指标卡。 */
QFrame *createMetricCard(const RelayMetricRule &rule,
                         QHash<int, QLabel *> &valueLabels,
                         QHash<int, QLabel *> &standardLabels,
                         QWidget *parent)
{
    auto *frame = new QFrame(parent);
    frame->setObjectName(QStringLiteral("MetricSummaryCard"));
    frame->setMinimumWidth(180);
    frame->setMaximumWidth(220);
    auto *layout = new QHBoxLayout(frame);
    layout->setContentsMargins(12, 7, 12, 7);
    layout->setSpacing(12);

    auto *captionBox = new QVBoxLayout();
    captionBox->setSpacing(2);
    auto *name = new QLabel(rule.name, frame);
    name->setObjectName(QStringLiteral("MetricSummaryName"));
    auto *standard = new QLabel(QStringLiteral("标准 %1").arg(compactRuleText(rule)), frame);
    standard->setObjectName(QStringLiteral("MetricSummaryStandard"));
    captionBox->addWidget(name);
    captionBox->addWidget(standard);

    auto *value = new QLabel(QStringLiteral("—"), frame);
    value->setObjectName(QStringLiteral("MetricSummaryValue"));
    value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    layout->addLayout(captionBox, 1);
    layout->addWidget(value);
    valueLabels.insert(rule.itemBit, value);
    standardLabels.insert(rule.itemBit, standard);
    return frame;
}

/** @brief 原型中的紧凑表头名称，阈值仍来自执行时规则快照。 */
QString compactMetricName(int itemBit, const QString &fallback)
{
    switch (itemBit) {
    case 6: return QStringLiteral("吸合时间");
    case 7: return QStringLiteral("释放时间");
    case 8: return QStringLiteral("吸合回跳");
    case 9: return QStringLiteral("吸合断开");
    case 10: return QStringLiteral("释放断开");
    case 11: return QStringLiteral("释放回跳");
    default: return fallback;
    }
}

/** @brief 按表头和全部数据行计算高度，禁止单轮表格内部滚动。 */
void fitTableHeightToRows(QTableWidget *table)
{
    if (table == nullptr)
        return;
    table->resizeRowsToContents();
    int height = table->horizontalHeader()->height()
                 + table->frameWidth() * 2 + 2;
    for (int row = 0; row < table->rowCount(); ++row)
        height += table->rowHeight(row);
    table->setFixedHeight(height);
    table->scrollToTop();
}

} // namespace

TaskMetricDialog::TaskMetricDialog(TaskMetricService *service,
                                   const QString &subTaskId,
                                   bool running,
                                   QWidget *parent)
    : QDialog(parent)
    , m_service(service)
    , m_subTaskId(subTaskId)
    , m_running(running)
    , m_refreshTimer(new QTimer(this))
{
    TaskMetricSnapshot initial;
    if (m_service && m_service->load(m_subTaskId, &initial)) {
        m_slot = initial.slot;
        m_profile = initial.profile;
        m_records = initial.records;
    }
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(
        QStringLiteral("%1 · %2 · %3")
            .arg(m_slot >= 0 ? QStringLiteral("工位 #%1").arg(m_slot + 1)
                             : QStringLiteral("历史任务"))
            .arg(m_profile.templateCode.isEmpty()
                     ? QStringLiteral("未选择继电器") : m_profile.templateCode)
            .arg(m_profile.testCaseName.isEmpty()
                     ? QStringLiteral("未选择测试案例") : m_profile.testCaseName));
    setObjectName(QStringLiteral("TaskMetricDialog"));
    setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    setWindowModality(Qt::NonModal);
    resize(1180, 740);
    setMinimumSize(780, 540);
    buildUi();
    reloadRecords();

    /* 执行期间自动读取Qt已经判定并落库的最新指标。 */
    m_refreshTimer->setInterval(500);
    connect(m_refreshTimer, &QTimer::timeout,
            this, &TaskMetricDialog::reloadRecords);
    if (m_running)
        m_refreshTimer->start();
}

void TaskMetricDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    QWidget *anchor = parentWidget() ? parentWidget()->window() : nullptr;
    QScreen *screen = anchor && anchor->windowHandle()
        ? anchor->windowHandle()->screen() : QGuiApplication::primaryScreen();
    const QRect available = screen ? screen->availableGeometry() : QRect(0, 0, 1280, 800);
    const QSize target(qMin(1180, available.width() - 48),
                       qMin(740, available.height() - 48));
    resize(target.expandedTo(minimumSize()));
    const QRect reference = anchor ? anchor->frameGeometry() : available;
    move(reference.center() - rect().center());
}

void TaskMetricDialog::updateLiveState(quint8 state,
                                       quint8 /*stepOrder*/,
                                       quint16 cycleIndex,
                                       quint16 /*progressPermille*/)
{
    QString liveText;
    if (state == 9U) {
        m_running = false;
        m_liveLabel->hide();
        return;
    } else if (state == 10U) {
        liveText = QStringLiteral("故障告警");
    } else if (state >= 1U && state <= 8U) {
        liveText = QStringLiteral("执行中 · 第%1轮").arg(qMax<quint16>(1U, cycleIndex));
    } else {
        liveText = m_running ? QStringLiteral("执行中") : QStringLiteral("待开始/已结束");
    }
    m_liveLabel->setText(liveText);
    m_liveLabel->show();
}

void TaskMetricDialog::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *titleBar = new QFrame(this);
    titleBar->setObjectName(QStringLiteral("TaskDialogTitleBar"));
    titleBar->setFixedHeight(42);
    auto *titleBarLayout = new QHBoxLayout(titleBar);
    titleBarLayout->setContentsMargins(16, 0, 10, 0);
    titleBarLayout->setSpacing(8);
    auto *windowTitleLabel = new QLabel(this->windowTitle(), titleBar);
    windowTitleLabel->setObjectName(QStringLiteral("TaskDialogWindowTitle"));
    auto *titleClose = new QPushButton(QStringLiteral("×"), titleBar);
    titleClose->setObjectName(QStringLiteral("TaskDialogTitleClose"));
    titleClose->setToolTip(QStringLiteral("关闭"));
    titleClose->setAccessibleName(QStringLiteral("关闭任务详情"));
    titleClose->setFixedSize(30, 30);
    connect(titleClose, &QPushButton::clicked, this, &QDialog::close);
    titleBarLayout->addWidget(windowTitleLabel);
    titleBarLayout->addStretch(1);
    m_liveLabel = new QLabel(QStringLiteral("执行中"), titleBar);
    m_liveLabel->setObjectName(QStringLiteral("TaskDialogLiveState"));
    m_liveLabel->setVisible(m_running);
    titleBarLayout->addWidget(m_liveLabel);
    titleBarLayout->addWidget(titleClose);
    WindowChrome::enableWindowDrag(this, titleBar);

    auto *body = new QWidget(this);
    body->setObjectName(QStringLiteral("TaskDialogBody"));
    auto *bodyLayout = new QVBoxLayout(body);
    bodyLayout->setContentsMargins(18, 16, 18, 14);
    bodyLayout->setSpacing(10);

    /* 单页内容放入滚动区，多轮卡片超出窗口时纵向滚动。 */
    auto *scroll = new QScrollArea(body);
    scroll->setObjectName(QStringLiteral("TaskRoundScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *page = new QWidget(scroll);
    auto *pageLayout = new QVBoxLayout(page);
    pageLayout->setContentsMargins(0, 0, 0, 0);
    pageLayout->setSpacing(10);

    /* 每轮一张卡片，纵向追加；卡片内上方线圈指标、下方触点表。 */
    m_roundLayout = new QVBoxLayout();
    m_roundLayout->setSpacing(10);
    pageLayout->addLayout(m_roundLayout);
    m_emptyLabel = new QLabel(QStringLiteral("暂无已落库的轮次数据"), page);
    m_emptyLabel->setObjectName(QStringLiteral("TaskMetricEmpty"));
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    pageLayout->addWidget(m_emptyLabel);
    pageLayout->addStretch(1);
    scroll->setWidget(page);

    auto *actions = new QHBoxLayout();
    actions->addStretch(1);
    auto *closeButton = new QPushButton(QStringLiteral("关闭"), body);
    closeButton->setObjectName(QStringLiteral("TaskDialogCloseButton"));
    closeButton->setMinimumWidth(84);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::close);
    actions->addWidget(closeButton);

    bodyLayout->addWidget(scroll, 1);
    bodyLayout->addLayout(actions);
    root->addWidget(titleBar);
    root->addWidget(body, 1);
}

void TaskMetricDialog::reloadRecords()
{
    TaskMetricSnapshot snapshot;
    if (!m_service || !m_service->load(m_subTaskId, &snapshot))
        return;
    m_slot = snapshot.slot;
    m_profile = snapshot.profile;
    m_records = snapshot.records;
    const QString status = snapshot.result.trimmed().toUpper();
    if (status == QStringLiteral("PASS") || status == QStringLiteral("FAIL")
        || status == QStringLiteral("ABORTED")) {
        m_running = false;
        /* 报告详情只展示已落库数据，不重复展示任务PASS/FAIL结论。 */
        m_liveLabel->hide();
        m_refreshTimer->stop();
    }

    /* 记录入库后不可变，仅在数量增长时刷新卡片，降低刷新开销。 */
    if (m_records.size() != m_lastRecordCount) {
        m_lastRecordCount = m_records.size();
        refreshRoundCards();
    }
}

const MeasureRecord *TaskMetricDialog::findRecord(int itemBit, int cycleNo,
                                                  const QString &channel) const
{
    for (const MeasureRecord &record : m_records) {
        if (record.itemBit() != itemBit || record.cycleNo() != cycleNo)
            continue;
        if (!channel.trimmed().isEmpty()
            && record.channel().compare(channel, Qt::CaseInsensitive) != 0) {
            continue;
        }
        return &record;
    }
    return nullptr;
}

int TaskMetricDialog::maxCycleNo() const
{
    int maxCycle = 0;
    for (const MeasureRecord &record : m_records)
        maxCycle = std::max(maxCycle, record.cycleNo());
    return maxCycle;
}

void TaskMetricDialog::refreshRoundCards()
{
    const QList<const RelayMetricRule *> coils = coilRules(m_profile);
    const RelayMetricRule *contactRule = ruleForItemBit(m_profile, 5);
    bool hasTimeRule = false;
    for (int itemBit : kRoundTimeBits) {
        if (ruleForItemBit(m_profile, itemBit) != nullptr) {
            hasTimeRule = true;
            break;
        }
    }
    const bool hasTable = contactRule != nullptr || hasTimeRule;

    /* 已有轮次的卡片原地刷新（轮次进行中数据逐步到齐），新轮次追加建卡。 */
    const int cycleCount = maxCycleNo();
    m_emptyLabel->setVisible(cycleCount == 0);
    for (int cycle = 1; cycle <= cycleCount; ++cycle) {
        RoundCard &round = m_roundCards[cycle];
        if (round.card == nullptr) {
            round.card = new QGroupBox(QStringLiteral("第%1轮").arg(cycle), this);
            round.card->setObjectName(QStringLiteral("MetricRoundCard"));
            auto *cardLayout = new QVBoxLayout(round.card);
            cardLayout->setContentsMargins(12, 8, 12, 12);
            cardLayout->setSpacing(8);
            /* 线圈功率与阻抗按原型使用独立摘要卡；步进电压另起三列。 */
            round.coilRow = new QHBoxLayout();
            round.coilRow->setSpacing(10);
            for (const RelayMetricRule *rule : coils) {
                if (rule->itemBit <= 1)
                    round.coilRow->addWidget(createMetricCard(*rule,
                                                              round.valueLabels,
                                                              round.standardLabels,
                                                              round.card));
            }
            round.coilRow->addStretch(1);
            cardLayout->addLayout(round.coilRow);
            round.stepUpRow = new QHBoxLayout();
            round.stepUpRow->setSpacing(10);
            bool hasStepUpMetrics = false;
            for (const RelayMetricRule *rule : coils) {
                if (rule->itemBit >= 2 && rule->itemBit <= 4) {
                    round.stepUpRow->addWidget(createMetricCard(*rule,
                                                                round.valueLabels,
                                                                round.standardLabels,
                                                                round.card), 1);
                    hasStepUpMetrics = true;
                }
            }
            if (hasStepUpMetrics) {
                round.stepUpRow->addStretch(1);
                cardLayout->addLayout(round.stepUpRow);
            }
            if (hasTable) {
                round.table = new QTableWidget(round.card);
                round.table->setColumnCount(RoundColumnCount);
                configureTable(round.table);
                round.table->setSortingEnabled(false);
                cardLayout->addWidget(round.table);
            }
            m_roundLayout->addWidget(round.card);
        }
        fillRoundCard(round, cycle);
    }
}

void TaskMetricDialog::fillRoundCard(RoundCard &round, int cycle)
{
    const QList<const RelayMetricRule *> coils = coilRules(m_profile);

    /* 卡片顶部摘要卡：名称、执行标准、实测值与单位。 */
    for (const RelayMetricRule *rule : coils) {
        QLabel *label = round.valueLabels.value(rule->itemBit);
        if (label == nullptr)
            continue;
        const MeasureRecord *record = findRecord(rule->itemBit, cycle, QString());
        QString valueText;
        if (record == nullptr) {
            valueText = QStringLiteral("—");
        } else if (!record->valid()) {
            valueText = QStringLiteral("无效");
        } else if (rule->itemBit == 3) {
            /* 保持电压为区间指标：LO=释放电压端、HI=吸合电压端，拼接低~高。 */
            const MeasureRecord *low = findRecord(3, cycle, QStringLiteral("LO"));
            const MeasureRecord *high = findRecord(3, cycle, QStringLiteral("HI"));
            if ((low != nullptr) && low->valid()
                && (high != nullptr) && high->valid()) {
                valueText = QStringLiteral("%1 ~ %2 %3")
                                .arg(low->value(), 0, 'f', 3)
                                .arg(high->value(), 0, 'f', 3)
                                .arg(rule->unit);
            } else {
                valueText = QStringLiteral("%1 %2")
                                .arg(record->value(), 0, 'f', 3).arg(rule->unit);
            }
        } else {
            valueText = QStringLiteral("%1 %2")
                            .arg(record->value(), 0, 'f', 3).arg(rule->unit);
        }
        label->setText(valueText);
        /* 线圈功率/阻抗仅作展示参考，不做超限颜色预警，统一中性色。 */
        label->setStyleSheet(QStringLiteral("color:#ebf3ff;"));
        QStringList tips;
        tips.append(metricFormula(rule->itemBit));
        tips.append(QStringLiteral("判定：%1").arg(outcomeText(record)));
        tips.append(QStringLiteral("规则：%1，%2")
                        .arg(rule->required ? QStringLiteral("必测")
                                            : QStringLiteral("选测"),
                             ruleRangeText(*rule)));
        if (record != nullptr && record->faultFlags() != 0U)
            tips.append(QStringLiteral("故障：0x%1（%2）")
                            .arg(record->faultFlags(), 0, 16)
                            .arg(decodeFaultFlags(record->faultFlags(), rule->itemBit)));
        label->setToolTip(tips.join(QStringLiteral("\n")));
    }

    if (round.table == nullptr)
        return;

    const RelayMetricRule *contactRule = ruleForItemBit(m_profile, 5);
    const QString contactUnit = contactRule != nullptr
                                    ? contactRule->unit
                                    : QStringLiteral("mΩ");

    /* 表头按用例绑定动态裁剪：未绑定的指标列隐藏。 */
    round.table->setHorizontalHeaderItem(
        RoundContactColumn, new QTableWidgetItem(QStringLiteral("触点组")));
    if (contactRule != nullptr) {
        round.table->setHorizontalHeaderItem(RoundNcColumn,
                                             headerItem(*contactRule)->clone());
        round.table->setHorizontalHeaderItem(RoundNoColumn,
                                             headerItem(*contactRule)->clone());
        round.table->horizontalHeaderItem(RoundNcColumn)->setText(
            QStringLiteral("NC\n（%1）").arg(compactRuleText(*contactRule)));
        round.table->horizontalHeaderItem(RoundNcColumn)->setToolTip(
            QStringLiteral("NC常闭触点（吸合前测量）\n%1\n判定规则：%2")
                .arg(metricFormula(5), ruleRangeText(*contactRule)));
        round.table->horizontalHeaderItem(RoundNoColumn)->setText(
            QStringLiteral("NO\n（%1）").arg(compactRuleText(*contactRule)));
        round.table->horizontalHeaderItem(RoundNoColumn)->setToolTip(
            QStringLiteral("NO常开触点（吸合后测量）\n%1\n判定规则：%2")
                .arg(metricFormula(5), ruleRangeText(*contactRule)));
    }
    round.table->setColumnHidden(RoundNcColumn, contactRule == nullptr);
    round.table->setColumnHidden(RoundNoColumn, contactRule == nullptr);
    for (int index = 0; index < 6; ++index) {
        const int itemBit = kRoundTimeBits[index];
        const RelayMetricRule *rule = ruleForItemBit(m_profile, itemBit);
        const int column = RoundPickupBreakColumn + index;
        if (rule != nullptr) {
            auto *item = headerItem(*rule);
            item->setText(QStringLiteral("%1\n（%2）")
                              .arg(compactMetricName(itemBit, rule->name),
                                   compactRuleText(*rule)));
            round.table->setHorizontalHeaderItem(column, item);
        }
        round.table->setColumnHidden(column, rule == nullptr);
    }

    /* 四行触点组：NC/NO电阻 + 6项时间指标。 */
    round.table->setRowCount(4);
    for (int group = 1; group <= 4; ++group) {
        const int row = group - 1;
        round.table->setItem(row, RoundContactColumn,
                             makeItem(QStringLiteral("G%1").arg(group)));
        const MeasureRecord *ncRecord = findRecord(
            5, cycle, QStringLiteral("NC%1").arg(group));
        const MeasureRecord *noRecord = findRecord(
            5, cycle, QStringLiteral("NO%1").arg(group));
        round.table->setItem(row, RoundNcColumn,
                             matrixCell(ncRecord, contactUnit, 5));
        round.table->setItem(row, RoundNoColumn,
                             matrixCell(noRecord, contactUnit, 5));
        const QString channel = QStringLiteral("G%1").arg(group);
        for (int index = 0; index < 6; ++index) {
            const int itemBit = kRoundTimeBits[index];
            const RelayMetricRule *rule = ruleForItemBit(m_profile, itemBit);
            const MeasureRecord *record = rule != nullptr
                                              ? findRecord(itemBit, cycle, channel)
                                              : nullptr;
            round.table->setItem(row, RoundPickupBreakColumn + index,
                                 matrixCell(record,
                                            rule != nullptr ? rule->unit
                                                            : QStringLiteral("ms"),
                                            itemBit));
        }
    }
    fitTableHeightToRows(round.table);
}
