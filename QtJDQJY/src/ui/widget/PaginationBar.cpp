/**
 * @file PaginationBar.cpp
 * @brief PaginationBar 实现。
 */
#include "PaginationBar.h"
#include <QHBoxLayout>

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

int PaginationBar::totalPages() const
{
    if (m_pageSize <= 0) return 1;
    int n = (m_total + m_pageSize - 1) / m_pageSize;
    return n < 1 ? 1 : n;
}

void PaginationBar::setPageSize(int n)
{
    if (n < 1) n = 1;
    m_pageSize = n;
    refresh();
}

void PaginationBar::setTotalCount(int total)
{
    m_total = total < 0 ? 0 : total;
    if (m_page > totalPages()) m_page = totalPages();
    refresh();
}

void PaginationBar::goToPage(int page)
{
    int p = qBound(1, page, totalPages());
    if (p == m_page) return;
    m_page = p;
    refresh();
}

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
