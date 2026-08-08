/**
 * @file DataStreamPanel.cpp
 * @brief 实时数据帧流表格控件实现。
 *
 * Author : LiangJie
 * Created: 2026-05-07
 */
#include "DataStreamPanel.h"
#include "ui/Theme.h"
#include <QHeaderView>
#include <QVBoxLayout>

/**
 * @brief 构造函数：初始化表格样式与列头。
 * @param parent 父窗口指针
 *
 * 表格共 8 列，垂直表头隐藏，禁用编辑与焦点，
 * 水平表头按内容自适应宽度，最后一列拉伸填充。
 * 字体使用 JetBrains Mono 10px，保持等宽对齐。
 */
DataStreamPanel::DataStreamPanel(QWidget *parent)
    : QWidget(parent)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(8);
    QStringList headers = {"步序号", "设定电压", "实测电压", "线圈电阻",
                           "触点状态", "吸合电压", "释放电压", "标记"};
    m_table->setHorizontalHeaderLabels(headers);
    m_table->verticalHeader()->setVisible(false);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setShowGrid(false);
    m_table->setAlternatingRowColors(false);
    m_table->setFocusPolicy(Qt::NoFocus);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setStretchLastSection(true);

    // 设置等宽字体，便于数值列对齐
    QFont monoFont("JetBrains Mono", 10);
    m_table->setFont(monoFont);
    m_table->horizontalHeader()->setFont(monoFont);

    root->addWidget(m_table);
}

/**
 * @brief 向表格追加一行扫描步数据。
 * @param e  数据条目，包含扫描步序号、各测量值及标记
 *
 * 流程：
 * 1. 按列组织字符串并创建 QTableWidgetItem；
 * 2. 第 0 列（步序号）使用暗淡色；
 * 3. 第 7 列（标记）根据 PICKUP/RELEASE 设置指定前景色；
 * 4. 其余列使用常规文本色；
 * 5. 若总行数超过 m_maxRows，从顶部移除旧行；
 * 6. 滚动到底部保持最新数据可见。
 */
void DataStreamPanel::addRow(const DataStreamPanel::Entry &e)
{
    int row = m_table->rowCount();
    m_table->insertRow(row);

    QStringList cells = { "#" + QString::number(e.stepIndex), e.setVoltage,
                          e.readVoltage, e.coilR, e.contactState,
                          e.pickupV, e.releaseV, e.mark };

    for (int c = 0; c < cells.size(); ++c) {
        auto *item = new QTableWidgetItem(cells[c]);
        if (c == 7) {
            // 标记列按内容着色
            if (e.mark == "PICKUP")
                item->setForeground(QColor("#67f7b1"));
            else if (e.mark == "RELEASE")
                item->setForeground(QColor("#f7b167"));
            else
                item->setForeground(Theme::Text);
        } else if (c == 0) {
            item->setForeground(Theme::TextDim);
        } else {
            item->setForeground(Theme::Text);
        }
        m_table->setItem(row, c, item);
    }

    while (m_table->rowCount() > m_maxRows)
        m_table->removeRow(0);

    m_table->scrollToBottom();
}

/**
 * @brief 清空表格，移除所有数据行。
 */
void DataStreamPanel::clear()
{
    m_table->setRowCount(0);
}
