/**
 * @file PaginationBar.cpp
 * @brief PaginationBar 实现。
 */
#include "PaginationBar.h"
#include <QHBoxLayout>

/**
 * @brief 构造函数：搭建分页栏布局并连接翻页信号。
 * @param parent 父窗口指针
 *
 * 布局：总数标签（左）+ 弹簧 + 上一页 / 页码框 / 总页数 / 下一页（右）。
 * 上一页/下一页与页码框的变更都会先更新 m_page、refresh()，再发出 pageChanged。
 */
PaginationBar::PaginationBar(QWidget *parent) : QWidget(parent)
{
    auto *h = new QHBoxLayout(this);
    h->setContentsMargins(0, 6, 0, 6);
    h->setSpacing(8);

    m_lblTotal = new QLabel("共 0 条", this);
    m_lblTotal->setStyleSheet("color:#8ea6c7; font-size:11px;");

    m_btnPrev = new QPushButton("上一页", this);
    m_btnNext = new QPushButton("下一页", this);
    m_btnPrev->setObjectName("GhostBtn");
    m_btnNext->setObjectName("GhostBtn");
    m_btnPrev->setMinimumWidth(72);
    m_btnNext->setMinimumWidth(72);

    auto *lblP = new QLabel("第", this);
    lblP->setStyleSheet("color:#8ea6c7;");
    m_pageEdit = new QSpinBox(this);
    m_pageEdit->setRange(1, 1);
    m_pageEdit->setMaximumWidth(64);
    auto *lblQ = new QLabel("页 /", this);
    lblQ->setStyleSheet("color:#8ea6c7;");
    m_lblTotalPages = new QLabel("1 页", this);
    m_lblTotalPages->setStyleSheet("color:#ebf3ff; font-family:'JetBrains Mono'; font-size:11px;");

    h->addWidget(m_lblTotal);
    h->addStretch();
    h->addWidget(m_btnPrev);
    h->addWidget(lblP);
    h->addWidget(m_pageEdit);
    h->addWidget(lblQ);
    h->addWidget(m_lblTotalPages);
    h->addWidget(m_btnNext);

    connect(m_btnPrev, &QPushButton::clicked, this, [this]() {
        if (m_page > 1) { m_page--; refresh(); emit pageChanged(m_page); }
    });
    connect(m_btnNext, &QPushButton::clicked, this, [this]() {
        if (m_page < totalPages()) { m_page++; refresh(); emit pageChanged(m_page); }
    });
    connect(m_pageEdit, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int v) {
        if (v != m_page) { m_page = v; refresh(); emit pageChanged(m_page); }
    });

    refresh();
}

/**
 * @brief 计算总页数。
 * @return 向上取整的总页数；无数据或 pageSize 非法时返回 1
 */
int PaginationBar::totalPages() const
{
    if (m_pageSize <= 0) return 1;
    int n = (m_total + m_pageSize - 1) / m_pageSize;
    return n < 1 ? 1 : n;
}

/**
 * @brief 设置每页条数并刷新显示。
 * @param n 每页条数，小于 1 时按 1 处理
 */
void PaginationBar::setPageSize(int n)
{
    if (n < 1) n = 1;
    m_pageSize = n;
    refresh();
}

/**
 * @brief 设置总记录数并刷新显示。
 * @param total 总记录数，负数按 0 处理
 *
 * 若当前页超出新的总页数，会被钳制到末页（不发出 pageChanged）。
 */
void PaginationBar::setTotalCount(int total)
{
    m_total = total < 0 ? 0 : total;
    if (m_page > totalPages()) m_page = totalPages();
    refresh();
}

/**
 * @brief 静默切到指定页。
 * @param page 目标页码，会被钳制到 [1, totalPages]
 *
 * 不发出 pageChanged 信号，用于视图查询完成后回填页码，避免信号回环。
 */
void PaginationBar::goToPage(int page)
{
    int p = qBound(1, page, totalPages());
    if (p == m_page) return;
    m_page = p;
    refresh();
}

/**
 * @brief 刷新全部控件显示。
 *
 * 更新总数/总页数文本，重设页码框范围与值（blockSignals 防止触发翻页），
 * 并按当前页位置切换上一页/下一页按钮使能。
 */
void PaginationBar::refresh()
{
    m_lblTotal->setText(QString("共 %1 条").arg(m_total));
    m_lblTotalPages->setText(QString("%1 页").arg(totalPages()));
    m_pageEdit->blockSignals(true);
    m_pageEdit->setRange(1, totalPages());
    m_pageEdit->setValue(m_page);
    m_pageEdit->blockSignals(false);
    m_btnPrev->setEnabled(m_page > 1);
    m_btnNext->setEnabled(m_page < totalPages());
}
