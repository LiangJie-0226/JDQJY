/**
 * @file ContactStateWidget.cpp
 * @brief 触点状态矩阵展示控件实现。
 *
 * Author : LiangJie
 * Created: 2026-05-07
 */
#include "ContactStateWidget.h"
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

namespace {
constexpr int kMinPairs = 2;
constexpr int kMaxPairs = 8;
}

/**
 * @brief 构造函数：初始化默认 2 组触点的状态矩阵。
 * @param parent 父窗口指针
 */
ContactStateWidget::ContactStateWidget(QWidget *parent)
    : QWidget(parent)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(16, 12, 16, 12);
    root->setSpacing(10);

    auto *title = new QLabel(QStringLiteral("触点状态矩阵"), this);
    title->setStyleSheet("color:#ebf3ff; font-weight:700; font-size:14px;");
    root->addWidget(title, 0, Qt::AlignLeft);

    m_grid = new QGridLayout();
    m_grid->setContentsMargins(0, 0, 0, 0);
    m_grid->setHorizontalSpacing(24);
    m_grid->setVerticalSpacing(8);
    root->addLayout(m_grid);

    root->addStretch();
    rebuildGrid();
}

/**
 * @brief 设置触点组数，并重建矩阵。
 * @param count 目标组数
 */
void ContactStateWidget::setPairCount(int count)
{
    count = qBound(kMinPairs, count, kMaxPairs);
    if (count == m_pairCount)
        return;
    m_pairCount = count;
    rebuildGrid();
}

/**
 * @brief 设置单对触点的 NC/NO 状态。
 * @param pair      组索引（0-based）
 * @param ncClosed  NC 是否闭合
 * @param noClosed  NO 是否闭合
 */
void ContactStateWidget::setContactState(int pair, bool ncClosed, bool noClosed)
{
    if (pair < 0 || pair >= m_dots.size())
        return;
    updateDot(m_dots[pair].nc, ncClosed);
    updateDot(m_dots[pair].no, noClosed);
}

/**
 * @brief 重置所有触点为断开状态。
 */
void ContactStateWidget::resetAll()
{
    for (auto &dot : m_dots) {
        updateDot(dot.nc, false);
        updateDot(dot.no, false);
    }
}

/**
 * @brief 重建整个矩阵布局。
 *
 * 清空旧布局，重新创建表头（NC / NO）与每行圆点。
 */
void ContactStateWidget::rebuildGrid()
{
    // 清除旧 widget
    while (QLayoutItem *item = m_grid->takeAt(0)) {
        if (auto *w = item->widget())
            w->deleteLater();
        delete item;
    }
    m_dots.clear();

    // 表头
    auto *hdrNc = new QLabel(QStringLiteral("NC"), this);
    auto *hdrNo = new QLabel(QStringLiteral("NO"), this);
    hdrNc->setStyleSheet("color:#8ea6c7; font-weight:700; font-size:11px;");
    hdrNo->setStyleSheet("color:#8ea6c7; font-weight:700; font-size:11px;");
    m_grid->addWidget(hdrNc, 0, 1, Qt::AlignCenter);
    m_grid->addWidget(hdrNo, 0, 2, Qt::AlignCenter);

    for (int i = 0; i < m_pairCount; ++i) {
        auto *name = new QLabel(QStringLiteral("PAIR-%1").arg(i + 1), this);
        name->setStyleSheet("color:#8ea6c7; font-size:11px;");

        StateDot dot;
        dot.nc = buildDot(false);
        dot.no = buildDot(false);
        m_dots.append(dot);

        m_grid->addWidget(name, i + 1, 0, Qt::AlignLeft | Qt::AlignVCenter);
        m_grid->addWidget(dot.nc, i + 1, 1, Qt::AlignCenter);
        m_grid->addWidget(dot.no, i + 1, 2, Qt::AlignCenter);
    }
}

/**
 * @brief 创建单个状态圆点标签。
 * @param closed 是否闭合
 * @return 配置好的 QLabel
 */
QLabel *ContactStateWidget::buildDot(bool closed)
{
    auto *dot = new QLabel(this);
    dot->setAlignment(Qt::AlignCenter);
    dot->setFixedSize(20, 20);
    updateDot(dot, closed);
    return dot;
}

/**
 * @brief 更新圆点的文本与颜色样式。
 * @param label  目标圆点标签
 * @param closed 是否闭合
 *
 * 闭合 → 绿色实心圆 `●`，断开 → 灰色空心圆 `○`。
 */
void ContactStateWidget::updateDot(QLabel *label, bool closed)
{
    if (!label)
        return;
    if (closed) {
        label->setText(QStringLiteral("●"));
        label->setStyleSheet("color:#67f7b1; font-size:14px;");
    } else {
        label->setText(QStringLiteral("○"));
        label->setStyleSheet("color:#5a6e8a; font-size:14px;");
    }
}
