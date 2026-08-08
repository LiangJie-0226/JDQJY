/**
 * @file StandardCompareWidget.cpp
 * @brief 标准值对比展示控件实现。
 *
 * Author : LiangJie
 * Created: 2026-05-07
 */
#include "StandardCompareWidget.h"
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

namespace {
/** @brief 预设的 6 条指标定义（名称 + 标准描述） */
const QVector<QPair<QString, QString>> kPresetDefs = {
    {QStringLiteral("吸合电压"), QStringLiteral("≤ 3.75V")},
    {QStringLiteral("释放电压"), QStringLiteral("≥ 0.50V")},
    {QStringLiteral("线圈电阻"), QStringLiteral("70.0 ~ 100.0Ω")},
    {QStringLiteral("触点电阻"), QStringLiteral("≤ 100.0mΩ")},
    {QStringLiteral("动作时间"), QStringLiteral("≤ 10.0ms")},
    {QStringLiteral("释放时间"), QStringLiteral("≤ 5.0ms")}
};
}

/**
 * @brief 构造函数：初始化标题与 6 行预设指标。
 * @param parent 父窗口指针
 */
StandardCompareWidget::StandardCompareWidget(QWidget *parent)
    : QWidget(parent)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(16, 12, 16, 12);
    root->setSpacing(10);

    auto *title = new QLabel(QStringLiteral("型号标准与实测对照"), this);
    title->setStyleSheet("color:#ebf3ff; font-weight:700; font-size:14px;");
    root->addWidget(title, 0, Qt::AlignLeft);

    initRows();
    for (auto &rw : m_rows) {
        auto *rowLayout = new QHBoxLayout();
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(12);
        rowLayout->addWidget(rw.name,     2, Qt::AlignLeft | Qt::AlignVCenter);
        rowLayout->addWidget(rw.standard, 3, Qt::AlignLeft | Qt::AlignVCenter);
        rowLayout->addWidget(rw.measured, 2, Qt::AlignLeft | Qt::AlignVCenter);
        rowLayout->addWidget(rw.result,   1, Qt::AlignCenter);
        root->addLayout(rowLayout);
    }

    root->addStretch();
}

/**
 * @brief 更新指定行的数据并刷新显示。
 * @param index 行索引 0..5
 * @param row   新的 CompareRow 数据
 */
void StandardCompareWidget::setRow(int index, const CompareRow &row)
{
    if (index < 0 || index >= m_rows.size())
        return;
    applyRow(m_rows[index], row);
}

/**
 * @brief 重置所有行为默认未测状态。
 */
void StandardCompareWidget::resetAll()
{
    for (int i = 0; i < m_rows.size(); ++i) {
        CompareRow r;
        r.name     = kPresetDefs[i].first;
        r.standard = kPresetDefs[i].second;
        r.measured = QStringLiteral("--");
        r.pass     = false;
        r.judged   = false;
        applyRow(m_rows[i], r);
    }
}

/**
 * @brief 初始化 6 行预设指标的界面控件。
 *
 * 创建每行的 name/standard/measured/result QLabel，
 * 默认状态为未测（灰色 "未测"）。
 */
void StandardCompareWidget::initRows()
{
    for (int i = 0; i < kPresetDefs.size(); ++i) {
        RowWidgets rw;
        rw.name = new QLabel(kPresetDefs[i].first, this);
        rw.name->setStyleSheet("color:#ebf3ff; font-weight:700; font-size:12px;");

        rw.standard = new QLabel(kPresetDefs[i].second, this);
        rw.standard->setStyleSheet("color:#8ea6c7; font-size:11px;");

        rw.measured = new QLabel(QStringLiteral("--"), this);
        rw.measured->setStyleSheet("color:#8ea6c7; font-size:12px;");

        rw.result = new QLabel(QStringLiteral("未测"), this);
        rw.result->setAlignment(Qt::AlignCenter);
        rw.result->setMinimumWidth(48);
        rw.result->setStyleSheet("color:#5a6e8a; font-size:11px; font-weight:700;");

        m_rows.append(rw);
    }
}

/**
 * @brief 将 CompareRow 数据应用到界面控件。
 * @param rw 界面控件组
 * @param r  数据
 *
 * 根据 judged / pass 状态切换结果标签的颜色：
 * - 未测 → 灰色 "未测"
 * - 通过 → 绿色 "PASS"
 * - 不通过 → 红色 "FAIL"
 */
void StandardCompareWidget::applyRow(RowWidgets &rw, const CompareRow &r)
{
    rw.name->setText(r.name);
    rw.standard->setText(r.standard);
    rw.measured->setText(r.measured);

    if (!r.judged) {
        rw.result->setText(QStringLiteral("未测"));
        rw.result->setStyleSheet("color:#5a6e8a; font-size:11px; font-weight:700;");
    } else if (r.pass) {
        rw.result->setText(QStringLiteral("PASS"));
        rw.result->setStyleSheet("color:#67f7b1; font-size:11px; font-weight:700;");
    } else {
        rw.result->setText(QStringLiteral("FAIL"));
        rw.result->setStyleSheet("color:#ff6b6b; font-size:11px; font-weight:700;");
    }
}
