/**
 * @file HistoryView.h
 * @brief 校验报告列表：按报告、型号、批次和开始时间范围查询。
 */
#ifndef HISTORYVIEW_H
#define HISTORYVIEW_H

#include <QHash>
#include <QPointer>
#include <QWidget>

class HistoryService;
class ReportService;
class RelayTestProfileService;
class TaskMetricService;
class TaskMetricDialog;
class QLineEdit;
class QDateTimeEdit;
class QComboBox;
class QPushButton;
class QTableWidget;
class QResizeEvent;
class QEvent;
class QObject;
class PaginationBar;

/** @class HistoryView @brief 子任务报告查询、详情查看和PDF导出视图。 */
class HistoryView final : public QWidget
{
    Q_OBJECT
public:
    HistoryView(HistoryService *historyService,
                ReportService *reportService,
                RelayTestProfileService *profileService,
                TaskMetricService *metricService,
                QWidget *parent = nullptr);

public slots:
    /** @brief 按当前过滤条件刷新报告列表。 */
    void reload();

protected:
    /** @brief 按报告字段重要性重新分配表格列宽。 */
    void resizeEvent(QResizeEvent *event) override;
    /** @brief 表格视口变宽后延迟重算列宽。 */
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void onSearchClicked();
    void onResetClicked();
    void onPageChanged(int page);

private:
    void buildUi();
    void reloadModelOptions();
    void openDetail(const QString &subTaskId);
    void exportReport(const QString &subTaskId);
    /** @brief 确认后级联删除一条历史记录（测量记录与规则快照一并清除）。 */
    void deleteRecord(const QString &subTaskId);
    QString subTaskIdAt(int row) const;
    void updateColumnWidths();

    HistoryService *m_historyService = nullptr;
    ReportService *m_reportService = nullptr;
    RelayTestProfileService *m_profileService = nullptr;
    TaskMetricService *m_metricService = nullptr;
    QLineEdit *m_reportNo = nullptr;
    QComboBox *m_model = nullptr;
    QLineEdit *m_batchNo = nullptr;
    QDateTimeEdit *m_from = nullptr;
    QDateTimeEdit *m_to = nullptr;
    QPushButton *m_searchButton = nullptr;
    QPushButton *m_resetButton = nullptr;
    QTableWidget *m_table = nullptr;
    PaginationBar *m_pager = nullptr;
    QHash<QString, QPointer<TaskMetricDialog>> m_detailDialogs;
    bool m_columnResizePending = false; ///< 防止视口连续缩放重复排队。
};

#endif // HISTORYVIEW_H
