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

/**
 * @brief 通用分页栏组件。
 *
 * 布局：左侧「共 N 条」总数标签，右侧 上一页 / 页码编辑框 / 总页数 / 下一页。
 * 页码变化通过 pageChanged() 信号外发；goToPage() 为静默切页，不发信号，
 * 供视图在查询完成后回填当前页，避免信号回环。
 */
class PaginationBar : public QWidget
{
    Q_OBJECT
public:
    explicit PaginationBar(QWidget *parent = nullptr);

    /** @brief 当前页码（1-based）。 */
    int currentPage() const { return m_page; }
    /** @brief 每页条数。 */
    int pageSize() const { return m_pageSize; }
    /** @brief 总记录数。 */
    int totalCount() const { return m_total; }
    /** @brief 总页数（至少为 1）。 */
    int totalPages() const;

    /**
     * @brief 设置每页条数并刷新显示。
     * @param n 每页条数，小于 1 时按 1 处理
     */
    void setPageSize(int n);

public slots:
    /** @brief 由视图查询完成后回调；保留当前页号但若超出范围会被钳制到末页。 */
    void setTotalCount(int total);

    /** @brief 主动切到指定页（不会触发 pageChanged，避免循环）。 */
    void goToPage(int page);

signals:
    /** @brief 用户翻页时发出。
     *  @param page 新的页码（1-based） */
    void pageChanged(int page);

private:
    /** @brief 刷新全部控件显示：总数、总页数、页码范围与按钮使能。 */
    void refresh();

    int m_page = 1;      ///< 当前页码（1-based）
    int m_pageSize = 20; ///< 每页条数
    int m_total = 0;     ///< 总记录数

    QPushButton *m_btnPrev = nullptr;     ///< 「上一页」按钮
    QPushButton *m_btnNext = nullptr;     ///< 「下一页」按钮
    QSpinBox *m_pageEdit = nullptr;       ///< 当前页码编辑框
    QLabel *m_lblTotalPages = nullptr;    ///< 总页数标签
    QLabel *m_lblTotal = nullptr;         ///< 总记录数标签
};

#endif // PAGINATIONBAR_H
