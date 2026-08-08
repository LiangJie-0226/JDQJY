/**
 * @file StepFlowPanel.cpp
 * @brief 步进升压流程步骤指示面板实现。
 *
 * Author : LiangJie
 * Created: 2026-05-07
 */
#include "StepFlowPanel.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QStyle>

namespace {
/** @brief 单步定义结构体，用于静态步骤表 */
struct StepDef { QString t; QString d; };

/** @brief 步进升压任务的标准8步流程定义。 */
const QVector<StepDef> kSteps = {
    {QStringLiteral("读取任务配置"),     QStringLiteral("读取型号、升压范围、步长、稳定时间和阈值")},
    {QStringLiteral("校验任务参数"),     QStringLiteral("检查完整性、取值范围和参数组合")},
    {QStringLiteral("安全状态确认"),     QStringLiteral("确认K0、NMOS断开，程控电源处于安全状态")},
    {QStringLiteral("采集系统准备"),     QStringLiteral("启动统一计时、ADC/DMA和触点边沿捕获")},
    {QStringLiteral("初始触点检查"),     QStringLiteral("确认NC闭合、NO断开")},
    {QStringLiteral("步进升压采集"),     QStringLiteral("只执行逐步升压并同步采集线圈与触点数据")},
    {QStringLiteral("吸合与保持判定"),   QStringLiteral("记录吸合指标并验证指定保持电压")},
    {QStringLiteral("汇总与安全收尾"),   QStringLiteral("NMOS断开、电源归零、K0断开并生成结论")}
};
}

/**
 * @brief 构造函数：初始化8步流程节点与6个实时指标卡。
 * @param parent 父窗口指针
 *
 * 所有步骤初始均为“待执行”，只有收到测试状态事件后才改变状态，
 * 避免界面在设备尚未执行时显示虚假的完成节点。
 */
StepFlowPanel::StepFlowPanel(QWidget *parent)
    : QWidget(parent)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(8);

    for (int i = 0; i < kSteps.size(); ++i) {
        auto row = buildStep(i + 1, kSteps[i].t, kSteps[i].d,
                             QStringLiteral("待执行"), "BadgeInfo");
        m_steps.append(row);
        root->addWidget(row.frame);
    }

    root->addSpacing(6);

    auto *grid = new QGridLayout();
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(8);
    auto m1 = buildMetric(QStringLiteral("当前电压"), QStringLiteral("--"),  "ValueCyan");
    auto m2 = buildMetric(QStringLiteral("线圈电流"), QStringLiteral("--"),  "ValueLime");
    auto m3 = buildMetric(QStringLiteral("触点状态"), QStringLiteral("--"),  "ValueLime");
    auto m4 = buildMetric(QStringLiteral("吸合电压"), QStringLiteral("--"),  "ValueCyan");
    auto m5 = buildMetric(QStringLiteral("吸合时间"), QStringLiteral("--"),  "ValueAmber");
    auto m6 = buildMetric(QStringLiteral("任务判定"), QStringLiteral("--"),  "ValueAmber");
    m_metrics << m1 << m2 << m3 << m4 << m5 << m6;
    auto wrap = [](QLabel *k, QLabel *v) {
        auto *card = new QFrame();
        card->setObjectName("MetricCard");
        auto *cl = new QVBoxLayout(card);
        cl->setContentsMargins(12, 10, 12, 10);
        cl->setSpacing(4);
        cl->addWidget(k);
        cl->addWidget(v);
        return card;
    };
    grid->addWidget(wrap(m1.k, m1.v), 0, 0);
    grid->addWidget(wrap(m2.k, m2.v), 0, 1);
    grid->addWidget(wrap(m3.k, m3.v), 0, 2);
    grid->addWidget(wrap(m4.k, m4.v), 1, 0);
    grid->addWidget(wrap(m5.k, m5.v), 1, 1);
    grid->addWidget(wrap(m6.k, m6.v), 1, 2);
    root->addLayout(grid);

    root->addStretch();
}

/**
 * @brief 构建单个流程节点行。
 * @param n          序号（圆标内显示）
 * @param title      步骤标题
 * @param desc       步骤描述
 * @param badge      徽章文本
 * @param badgeName  徽章 QSS objectName
 * @return StepRow 结构体
 *
 * 行内布局：序号圆标（左）+ 垂直标题/描述（中，拉伸）+ 状态徽章（右）。
 */
StepFlowPanel::StepRow StepFlowPanel::buildStep(int n, const QString &title, const QString &desc,
                                                const QString &badge, const QString &badgeName)
{
    StepRow row;
    row.frame = new QFrame(this);
    row.frame->setObjectName("StepRow");

    auto *h = new QHBoxLayout(row.frame);
    h->setContentsMargins(12, 11, 12, 11);
    h->setSpacing(10);

    row.idx = new QLabel(QString::number(n), row.frame);
    row.idx->setFixedSize(24, 24);
    row.idx->setAlignment(Qt::AlignCenter);
    row.idx->setStyleSheet("background:rgba(85,216,255,40); color:#55d8ff; border-radius:12px; font-weight:700; font-size:11px;");

    auto *col = new QVBoxLayout();
    col->setContentsMargins(0, 0, 0, 0);
    col->setSpacing(2);
    row.title = new QLabel(title, row.frame);
    row.title->setStyleSheet("color:#ebf3ff; font-weight:700; font-size:12px;");
    row.desc = new QLabel(desc, row.frame);
    row.desc->setStyleSheet("color:#8ea6c7; font-size:10px;");
    row.desc->setWordWrap(true);
    col->addWidget(row.title);
    col->addWidget(row.desc);

    row.badge = new QLabel(badge, row.frame);
    row.badge->setObjectName(badgeName);
    row.badge->setAlignment(Qt::AlignCenter);
    row.badge->setMinimumWidth(48);

    h->addWidget(row.idx, 0, Qt::AlignTop);
    h->addLayout(col, 1);
    h->addWidget(row.badge, 0, Qt::AlignTop);
    return row;
}

/**
 * @brief 构建单个指标卡的数据标签对。
 * @param k             指标名称
 * @param v             初始数值
 * @param valueObjName  数值标签的 QSS objectName
 * @return Metric 结构体（仅包含两个 QLabel 指针）
 */
StepFlowPanel::Metric StepFlowPanel::buildMetric(const QString &k, const QString &v, const QString &valueObjName)
{
    Metric m;
    m.k = new QLabel(k, this);
    m.k->setStyleSheet("color:#8ea6c7; font-size:10px;");
    m.v = new QLabel(v, this);
    m.v->setObjectName(valueObjName);
    m.v->setStyleSheet("font-size:18px;");
    return m;
}

/**
 * @brief 更新指定流程节点的状态显示。
 * @param index  节点索引 0..7
 * @param status 状态："done" / "active" / 其它（视为 todo）
 *
 * 根据 status 切换徽章文本、objectName 及外框 active 属性，
 * 并调用 unpolish/polish 刷新 QSS 样式。
 */
void StepFlowPanel::updateStep(int index, const QString &status)
{
    if (index < 0 || index >= m_steps.size()) return;
    auto &row = m_steps[index];
    QString text;
    QString objName;
    if (status == "done")     { text = QStringLiteral("完成");   objName = "BadgeOk"; }
    else if (status == "active") { text = QStringLiteral("进行中"); objName = "BadgeWarn"; }
    else                      { text = QStringLiteral("待执行"); objName = "BadgeInfo"; }

    row.badge->setText(text);
    row.badge->setObjectName(objName);
    row.badge->style()->unpolish(row.badge);
    row.badge->style()->polish(row.badge);

    row.frame->setProperty("active", status == "active");
    row.frame->style()->unpolish(row.frame);
    row.frame->style()->polish(row.frame);
}

/**
 * @brief 更新指定指标卡的数值与颜色。
 * @param index         指标卡索引 0..5
 * @param valueText     新的显示文本
 * @param colorObjName  新的 QSS objectName（可为空，仅更新文本）
 */
void StepFlowPanel::setMetric(int index, const QString &valueText, const QString &colorObjName)
{
    if (index < 0 || index >= m_metrics.size()) return;
    auto &m = m_metrics[index];
    m.v->setText(valueText);
    if (!colorObjName.isEmpty()) {
        m.v->setObjectName(colorObjName);
        m.v->style()->unpolish(m.v);
        m.v->style()->polish(m.v);
    }
}

/**
 * @brief 重置所有步骤与指标卡到初始状态。
 *
 * 所有步骤恢复为 "todo"，所有指标卡数值恢复为 "--"。
 */
void StepFlowPanel::resetAll()
{
    for (int i = 0; i < m_steps.size(); ++i)
        updateStep(i, "todo");
    for (auto &m : m_metrics)
        m.v->setText("--");
}
