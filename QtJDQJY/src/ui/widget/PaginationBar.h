/**
 * @file PaginationBar.h
 * @brief 通用分页栏：上一页/下一页/当前页/总页数/总数。
 *
 * 设置 totalCount 与 pageSize 后，组件自动算出总页数；用户切页时发出
 * pageChanged(newPage)。视图收到信号 → 重新查询 → setTotalCount 刷新。
 */
#ifndef PAGINATIONBAR_H
#define PAGINATIONBAR_H

#include <QWidget>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>

class PaginationBar : public QWidget
{
    Q_OBJECT
public:
    explicit PaginationBar(QWidget *parent = nullptr);

    int currentPage() const { return m_page; }
    int pageSize() const { return m_pageSize; }
    int totalCount() const { return m_total; }
    int totalPages() const;

    void setPageSize(int n);

public slots:
    /// 由视图查询完成后回调；保留当前页号但若超出范围会被钳制到末页
    void setTotalCount(int total);

    /// 主动切到指定页（不会触发 pageChanged，避免循环）
    void goToPage(int page);

signals:
    void pageChanged(int page);

private:
    void refresh();

    int m_page = 1;
    int m_pageSize = 20;
    int m_total = 0;

    QPushButton *m_btnPrev = nullptr;
    QPushButton *m_btnNext = nullptr;
    QSpinBox *m_pageEdit = nullptr;
    QLabel *m_lblTotalPages = nullptr;
    QLabel *m_lblTotal = nullptr;
};

#endif // PAGINATIONBAR_H
