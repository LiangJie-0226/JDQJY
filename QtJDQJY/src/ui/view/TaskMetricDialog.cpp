/**
 * @file TaskMetricDialog.cpp
 * @brief 当前工位任务指标计算详情弹框实现。
 */
#include "TaskMetricDialog.h"

#include "model/MeasureRecord.h"
#include "model/SubTask.h"
#include "persist/Repository/MeasureRecordRepo.h"
#include "persist/Repository/SubTaskRepo.h"

#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace {

/** @brief 顶部全局指标表列定义。 */
enum GlobalColumn
{
    GlobalNameColumn = 0,
    GlobalValueColumn,
    GlobalRuleColumn,
    GlobalOutcomeColumn,
    GlobalRemarkColumn,
    GlobalColumnCount
};

/** @brief 下方通道指标表列定义。 */
enum ChannelColumn
{
    ChannelCycleColumn = 0,
    ChannelNameColumn,
    ChannelNameValueColumn,
    ChannelValueColumn,
    ChannelOutcomeColumn,
    ChannelTimestampColumn,
    ChannelFaultColumn,
    ChannelRemarkColumn,
    ChannelColumnCount
};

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

/**
 * @brief 合并数据库说明、计算方式与型号规则，形成完整备注。
 * @param rule 当前任务冻结的数据库指标规则。
 */
QString metricRemark(const RelayMetricRule &rule)
{
    QStringList parts;
    if (!rule.description.trimmed().isEmpty())
        parts.append(QStringLiteral("说明：%1").arg(rule.description.trimmed()));
    parts.append(metricFormula(rule.itemBit));
    parts.append(QStringLiteral("规则：%1，%2")
                     .arg(rule.required ? QStringLiteral("必测") : QStringLiteral("选测"),
                          ruleRangeText(rule)));
    return parts.join(QStringLiteral("；"));
}

/** @brief 返回实测值文本，无效采样明确显示为“无效”。 */
QString measuredValueText(const MeasureRecord *record, const QString &unit)
{
    if (record == nullptr)
        return QStringLiteral("等待数据");
    if (!record->valid())
        return QStringLiteral("无效");
    return QStringLiteral("%1 %2").arg(record->value(), 0, 'f', 3).arg(unit);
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

/** @brief 按记录关联主键寻找其冻结的数据库规则。 */
const RelayMetricRule *ruleForRecord(const MeasureRecord &record,
                                     const RelayTestProfile &profile)
{
    for (const RelayMetricRule &rule : profile.metrics) {
        if ((rule.linkId > 0 && rule.linkId == record.templateLinkId())
            || (rule.linkId <= 0 && rule.itemBit == record.itemBit()
                && rule.channel.compare(record.channel(), Qt::CaseInsensitive) == 0)) {
            return &rule;
        }
    }
    return nullptr;
}

/** @brief 为只读指标表统一设置交互与列宽策略。 */
void configureTable(QTableWidget *table, int stretchColumn)
{
    table->setAlternatingRowColors(true);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->verticalHeader()->setVisible(false);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(stretchColumn, QHeaderView::Stretch);
    table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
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
    setWindowTitle(QStringLiteral("工位 #%1 当前任务指标").arg(m_slot + 1));
    setObjectName(QStringLiteral("TaskMetricDialog"));
    resize(1280, 760);
    buildUi();
    reloadRecords();

    /* 执行期间自动读取Qt已经判定并落库的最新指标。 */
    m_refreshTimer->setInterval(500);
    connect(m_refreshTimer, &QTimer::timeout,
            this, &TaskMetricDialog::reloadRecords);
    if (m_running)
        m_refreshTimer->start();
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

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setWordWrap(true);
    m_summaryLabel->setObjectName(QStringLiteral("MutedText"));

    auto *globalTitle = new QLabel(QStringLiteral("全局指标"), this);
    globalTitle->setObjectName(QStringLiteral("SectionTitle"));
    m_globalTable = new QTableWidget(this);
    m_globalTable->setColumnCount(GlobalColumnCount);
    m_globalTable->setHorizontalHeaderLabels({
        QStringLiteral("指标"), QStringLiteral("当前值"), QStringLiteral("判定规则"),
        QStringLiteral("结果"), QStringLiteral("备注")});
    configureTable(m_globalTable, GlobalRemarkColumn);
    m_globalTable->setMinimumHeight(230);

    auto *channelTitle = new QLabel(QStringLiteral("通道指标明细"), this);
    channelTitle->setObjectName(QStringLiteral("SectionTitle"));
    m_channelTable = new QTableWidget(this);
    m_channelTable->setColumnCount(ChannelColumnCount);
    m_channelTable->setHorizontalHeaderLabels({
        QStringLiteral("轮次"), QStringLiteral("指标"), QStringLiteral("通道"),
        QStringLiteral("实测值"), QStringLiteral("结果"), QStringLiteral("MCU时间戳"),
        QStringLiteral("故障标志"), QStringLiteral("备注")});
    configureTable(m_channelTable, ChannelRemarkColumn);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);

    root->addWidget(titleLabel);
    root->addWidget(m_summaryLabel);
    root->addWidget(globalTitle);
    root->addWidget(m_globalTable);
    root->addWidget(channelTitle);
    root->addWidget(m_channelTable, 1);
    root->addWidget(buttons);
}

void TaskMetricDialog::reloadRecords()
{
    /* 查询任务状态，完成后停止定时刷新但保留最终指标。 */
    SubTask task;
    QString taskState = m_running ? QStringLiteral("执行中")
                                  : QStringLiteral("待开始/已停止");
    if (!m_subTaskId.isEmpty() && SubTaskRepo::findById(m_subTaskId, &task)) {
        if (task.outcome() == TestOutcome::Pass) {
            taskState = QStringLiteral("已完成（通过）");
            m_running = false;
        } else if (task.outcome() == TestOutcome::Fail) {
            taskState = QStringLiteral("已完成（不通过）");
            m_running = false;
        } else {
            taskState = QStringLiteral("执行中");
        }
        if (!m_running)
            m_refreshTimer->stop();
    }

    const QList<MeasureRecord> records = m_subTaskId.isEmpty()
                                             ? QList<MeasureRecord>{}
                                             : MeasureRecordRepo::findBySubTask(m_subTaskId);
    showMetrics(records);

    int passCount = 0;
    int failCount = 0;
    int invalidCount = 0;
    for (const MeasureRecord &record : records) {
        if (!record.valid())
            ++invalidCount;
        if (record.outcome() == TestOutcome::Pass)
            ++passCount;
        else if (record.outcome() == TestOutcome::Fail)
            ++failCount;
    }
    m_summaryLabel->setText(
        QStringLiteral("任务号：%1　状态：%2　数据库规则：%3条　已接收：%4条　通过：%5　不通过：%6　无效：%7")
            .arg(m_taskId == 0U ? QStringLiteral("尚未启动") : QString::number(m_taskId))
            .arg(taskState)
            .arg(m_profile.metrics.size()).arg(records.size())
            .arg(passCount).arg(failCount).arg(invalidCount));
}

void TaskMetricDialog::showMetrics(const QList<MeasureRecord> &records)
{
    QList<const RelayMetricRule *> globalRules;
    QList<const RelayMetricRule *> channelRules;
    for (const RelayMetricRule &rule : m_profile.metrics) {
        if (rule.channel.trimmed().isEmpty())
            globalRules.append(&rule);
        else
            channelRules.append(&rule);
    }

    /*
     * 顶部全局区按轮次保留所有结果。Qt每收到一次MCU指标就落库，下一次
     * 500 ms刷新会新增对应行，不覆盖前一轮，便于观察老化趋势。
     */
    QList<const MeasureRecord *> globalRecords;
    for (const MeasureRecord &record : records) {
        const RelayMetricRule *rule = ruleForRecord(record, m_profile);
        if (rule != nullptr && rule->channel.trimmed().isEmpty()
            && (record.channel().trimmed().isEmpty()
                || record.channel().compare(QStringLiteral("ALL"),
                                            Qt::CaseInsensitive) == 0)) {
            globalRecords.append(&record);
        }
    }
    m_globalTable->setSortingEnabled(false);
    const int globalRowCount = globalRecords.isEmpty()
                                   ? globalRules.size() : globalRecords.size();
    m_globalTable->setRowCount(globalRowCount);
    for (int row = 0; row < globalRowCount; ++row) {
        const MeasureRecord *record = globalRecords.isEmpty()
                                          ? nullptr : globalRecords.at(row);
        const RelayMetricRule *rule = record != nullptr
                                          ? ruleForRecord(*record, m_profile)
                                          : globalRules.at(row);
        if (rule == nullptr)
            continue;
        const QString nameText = record != nullptr
                                     ? QStringLiteral("第%1轮 · %2")
                                           .arg(record->cycleNo()).arg(rule->name)
                                     : rule->name;
        m_globalTable->setItem(row, GlobalNameColumn, makeItem(nameText));
        m_globalTable->setItem(row, GlobalValueColumn,
                               makeItem(measuredValueText(record, rule->unit)));
        m_globalTable->setItem(row, GlobalRuleColumn, makeItem(ruleRangeText(*rule)));
        m_globalTable->setItem(row, GlobalOutcomeColumn,
                               makeItem(outcomeText(record), outcomeColor(record)));
        m_globalTable->setItem(row, GlobalRemarkColumn, makeItem(metricRemark(*rule)));
    }
    m_globalTable->setSortingEnabled(true);

    /* 通道区域优先展示已产生的每轮实测明细；无数据时展示数据库通道规则。 */
    QList<const MeasureRecord *> channelRecords;
    for (const MeasureRecord &record : records) {
        const RelayMetricRule *rule = ruleForRecord(record, m_profile);
        /* NC/NO以及时间指标G1～G4进入明细；ALL只在顶部展示。 */
        if (rule != nullptr && !record.channel().trimmed().isEmpty()
            && record.channel().compare(QStringLiteral("ALL"), Qt::CaseInsensitive) != 0) {
            channelRecords.append(&record);
        }
    }
    const int rowCount = channelRecords.isEmpty()
                             ? channelRules.size() : channelRecords.size();
    m_channelTable->setSortingEnabled(false);
    m_channelTable->setRowCount(rowCount);
    for (int row = 0; row < rowCount; ++row) {
        const MeasureRecord *record = channelRecords.isEmpty()
                                          ? nullptr : channelRecords.at(row);
        const RelayMetricRule *rule = record != nullptr
                                          ? ruleForRecord(*record, m_profile)
                                          : channelRules.at(row);
        if (rule == nullptr)
            continue;

        m_channelTable->setItem(row, ChannelCycleColumn,
                                makeItem(record != nullptr
                                             ? QString::number(record->cycleNo())
                                             : QStringLiteral("—")));
        m_channelTable->setItem(row, ChannelNameColumn, makeItem(rule->name));
        m_channelTable->setItem(row, ChannelNameValueColumn,
                                makeItem(record != nullptr ? record->channel()
                                                           : rule->channel));
        m_channelTable->setItem(row, ChannelValueColumn,
                                makeItem(measuredValueText(record, rule->unit)));
        m_channelTable->setItem(row, ChannelOutcomeColumn,
                                makeItem(outcomeText(record), outcomeColor(record)));
        m_channelTable->setItem(row, ChannelTimestampColumn,
                                makeItem(record != nullptr
                                             ? QStringLiteral("%1 us").arg(record->timestampUs())
                                             : QStringLiteral("—")));
        m_channelTable->setItem(row, ChannelFaultColumn,
                                makeItem(record != nullptr
                                             ? QStringLiteral("0x%1").arg(record->faultFlags(), 8, 16,
                                                                          QLatin1Char('0'))
                                             : QStringLiteral("—")));
        m_channelTable->setItem(row, ChannelRemarkColumn, makeItem(metricRemark(*rule)));
    }
    m_channelTable->setSortingEnabled(true);

    m_globalTable->setVisible(!globalRules.isEmpty());
    m_channelTable->setVisible(!channelRules.isEmpty());
}
