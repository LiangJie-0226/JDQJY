/**
 * @file TaskMetricDialog.cpp
 * @brief 工位任务详情弹框实现：每轮一张卡片，线圈指标置顶、触点表格在下。
 */
#include "TaskMetricDialog.h"

#include "model/MeasureRecord.h"
#include "model/SubTask.h"
#include "persist/Repository/MeasureRecordRepo.h"
#include "persist/Repository/SubTaskRepo.h"

#include <QDialogButtonBox>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QScrollArea>
#include <QSizePolicy>
#include <QTableWidget>
#include <QTimer>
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
    case 3:  return QStringLiteral("计算：取吸合电压与释放电压的区间值");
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
    const QString value = QStringLiteral("%1").arg(record->value(), 0, 'f', 3);
    auto *item = makeItem(value, outcomeColor(record));
    QStringList tips;
    tips.append(QStringLiteral("%1 %2").arg(value, unit));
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

/** @brief 生成表头项：名称(单位)，悬停给出计算方式与判定规则。 */
QTableWidgetItem *headerItem(const RelayMetricRule &rule)
{
    auto *item = new QTableWidgetItem(
        QStringLiteral("%1(%2)").arg(rule.name, rule.unit));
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
    table->setAlternatingRowColors(true);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->verticalHeader()->setVisible(false);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(RoundContactColumn,
                                                    QHeaderView::ResizeToContents);
    table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    table->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    table->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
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

TaskMetricDialog::TaskMetricDialog(int slot,
                                   quint32 taskId,
                                   const QString &subTaskId,
                                   const RelayTestProfile &profile,
                                   bool running,
                                   QWidget *parent)
    : QDialog(parent)
    , m_slot(slot)
    , m_taskId(taskId)
    , m_subTaskId(subTaskId)
    , m_profile(profile)
    , m_running(running)
    , m_refreshTimer(new QTimer(this))
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(QStringLiteral("工位 #%1 任务详情").arg(m_slot + 1));
    setObjectName(QStringLiteral("TaskMetricDialog"));
    resize(1280, 780);
    buildUi();
    reloadRecords();

    /* 执行期间自动读取Qt已经判定并落库的最新指标。 */
    m_refreshTimer->setInterval(500);
    connect(m_refreshTimer, &QTimer::timeout,
            this, &TaskMetricDialog::reloadRecords);
    if (m_running)
        m_refreshTimer->start();
}

void TaskMetricDialog::updateLiveState(quint8 state,
                                       quint8 /*stepOrder*/,
                                       quint16 cycleIndex,
                                       quint16 progressPermille)
{
    QString liveText;
    if (state == 9U) {
        liveText = QStringLiteral("任务完成");
    } else if (state == 10U) {
        liveText = QStringLiteral("故障告警");
    } else if (state >= 1U && state <= 8U) {
        liveText = QStringLiteral("执行中 · 第%1轮 · 进度%2%")
                       .arg(cycleIndex)
                       .arg(double(progressPermille) / 10.0, 0, 'f', 1);
    } else {
        liveText = m_running ? QStringLiteral("执行中") : QStringLiteral("待开始/已结束");
    }
    m_liveLabel->setText(liveText);
}

void TaskMetricDialog::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(10);

    auto *titleLabel = new QLabel(
        QStringLiteral("工位 #%1 · %2 · %3")
            .arg(m_slot + 1)
            .arg(m_profile.templateCode.isEmpty()
                     ? QStringLiteral("未选择继电器") : m_profile.templateCode)
            .arg(m_profile.testCaseName.isEmpty()
                     ? QStringLiteral("未选择测试案例") : m_profile.testCaseName),
        this);
    titleLabel->setObjectName(QStringLiteral("DialogTitle"));

    auto *headerRow = new QHBoxLayout();
    headerRow->addStretch(1);
    m_liveLabel = new QLabel(m_running ? QStringLiteral("执行中") : QStringLiteral("待开始/已结束"),
                             this);
    m_liveLabel->setObjectName(QStringLiteral("MutedText"));
    headerRow->addWidget(m_liveLabel);

    /* 单页内容放入滚动区，多轮卡片超出窗口时纵向滚动。 */
    auto *scroll = new QScrollArea(this);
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
    pageLayout->addStretch(1);
    scroll->setWidget(page);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);

    root->addWidget(titleLabel);
    root->addLayout(headerRow);
    root->addWidget(scroll, 1);
    root->addWidget(buttons);
}

void TaskMetricDialog::reloadRecords()
{
    /* 查询任务状态，完成后停止定时刷新但保留最终指标。 */
    SubTask task;
    if (!m_subTaskId.isEmpty() && SubTaskRepo::findById(m_subTaskId, &task)) {
        if (task.outcome() == TestOutcome::Pass
            || task.outcome() == TestOutcome::Fail) {
            m_running = false;
            if (m_liveLabel->text() == QStringLiteral("执行中"))
                m_liveLabel->setText(QStringLiteral("任务结束"));
        }
        if (!m_running)
            m_refreshTimer->stop();
    }

    m_records = m_subTaskId.isEmpty()
                    ? QList<MeasureRecord>{}
                    : MeasureRecordRepo::findBySubTask(m_subTaskId);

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
    const int cycleCount = std::max(maxCycleNo(), hasTable || !coils.isEmpty() ? 1 : 0);
    for (int cycle = 1; cycle <= cycleCount; ++cycle) {
        RoundCard &round = m_roundCards[cycle];
        if (round.card == nullptr) {
            round.card = new QGroupBox(QStringLiteral("第%1轮").arg(cycle), this);
            round.card->setObjectName(QStringLiteral("MetricRoundCard"));
            auto *cardLayout = new QVBoxLayout(round.card);
            cardLayout->setContentsMargins(12, 8, 12, 12);
            cardLayout->setSpacing(8);
            /* 线圈指标标签行：每个绑定线圈指标一个“名称: 值 单位”标签。 */
            round.coilRow = new QHBoxLayout();
            round.coilRow->setSpacing(18);
            for (int index = 0; index < coils.size(); ++index) {
                auto *label = new QLabel(round.card);
                label->setObjectName(QStringLiteral("MutedText"));
                round.coilLabels.append(label);
                round.coilRow->addWidget(label);
            }
            round.coilRow->addStretch(1);
            cardLayout->addLayout(round.coilRow);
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

    /* 卡片顶部线圈标签：名称: 数值 单位，颜色=判定，悬停给出公式与规则。 */
    for (int index = 0; index < coils.size() && index < round.coilLabels.size(); ++index) {
        const RelayMetricRule *rule = coils.at(index);
        QLabel *label = round.coilLabels.at(index);
        const MeasureRecord *record = findRecord(rule->itemBit, cycle, QString());
        QString valueText;
        if (record == nullptr) {
            valueText = QStringLiteral("—");
        } else if (!record->valid()) {
            valueText = QStringLiteral("无效");
        } else {
            valueText = QStringLiteral("%1 %2")
                            .arg(record->value(), 0, 'f', 3).arg(rule->unit);
        }
        label->setText(QStringLiteral("%1：%2").arg(rule->name, valueText));
        label->setStyleSheet(
            QStringLiteral("color:%1;").arg(outcomeColor(record).name()));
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
            QStringLiteral("NC(%1)").arg(contactRule->unit));
        round.table->horizontalHeaderItem(RoundNcColumn)->setToolTip(
            QStringLiteral("NC常闭触点（吸合前测量）\n%1\n判定规则：%2")
                .arg(metricFormula(5), ruleRangeText(*contactRule)));
        round.table->horizontalHeaderItem(RoundNoColumn)->setText(
            QStringLiteral("NO(%1)").arg(contactRule->unit));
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
        if (rule != nullptr)
            round.table->setHorizontalHeaderItem(column, headerItem(*rule));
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
