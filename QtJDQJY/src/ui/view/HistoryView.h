/**
 * @file HistoryView.h
 * @brief 历史记录视图（筛选 + 分页 + 详情/导出）。
 *
 * 顶部筛选行（DUT SN / 批次 / 时间范围 / 结果）→ 中央 QTableWidget →
 * 底部 PaginationBar。双击行或点「查看详情」打开 SessionDetailDialog。
 */
#ifndef HISTORYVIEW_H
#define HISTORYVIEW_H

#include <QWidget>

class HistoryService;
class ReportService;
class QLineEdit;
class QDateTimeEdit;
class QComboBox;
class QPushButton;
class QTableWidget;
class PaginationBar;

class HistoryView : public QWidget
{
    Q_OBJECT
public:
    HistoryView(HistoryService *hist, ReportService *rep, QWidget *parent = nullptr);

public slots:
    void reload();

private slots:
    void onSearchClicked();
    void onResetClicked();
    void onDetailClicked();
    void onExportSelectedClicked();
    void onPageChanged(int);

private:
    void buildUi();
    int  selectedSessionId() const;

    HistoryService *m_hist = nullptr;
    ReportService  *m_rep = nullptr;

    QLineEdit *m_dutSn = nullptr;
    QLineEdit *m_dutLot = nullptr;
    QDateTimeEdit *m_from = nullptr;
    QDateTimeEdit *m_to = nullptr;
    QComboBox *m_result = nullptr;
    QPushButton *m_btnSearch = nullptr;
    QPushButton *m_btnReset = nullptr;
    QPushButton *m_btnDetail = nullptr;
    QPushButton *m_btnExport = nullptr;
    QTableWidget *m_table = nullptr;
    PaginationBar *m_pager = nullptr;
};

#endif // HISTORYVIEW_H
