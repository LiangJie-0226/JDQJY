/**
 * @file HistoryView.h
 * @brief 校验报告列表：按报告、型号、批次和开始时间范围查询。
 */
#ifndef HISTORYVIEW_H
#define HISTORYVIEW_H

#include <QHash>
#include <QPointer>
#include <QObject>

class HistoryService;
class ReportService;
class RelayTestProfileService;
class TaskMetricService;
class TaskMetricDialog;
class QQuickItem;
class QUrl;

/** @class HistoryView @brief 子任务报告查询、详情查看和PDF导出视图。 */
class HistoryView final : public QObject
{
    Q_OBJECT
public:
    HistoryView(HistoryService *historyService,
                ReportService *reportService,
                RelayTestProfileService *profileService,
                TaskMetricService *metricService,
                QQuickItem *page, QObject *parent = nullptr);

public slots:
    /** @brief 按当前过滤条件刷新报告列表。 */
    void reload();

private slots:
    void onSearchClicked();
    void onResetClicked();
    void onPageChanged(int page);
    void openDetail(const QString &subTaskId);
    void exportReport(const QString &subTaskId, const QUrl &url);
    void deleteRecord(const QString &subTaskId);

private:
    void buildUi(QQuickItem *page);
    void reloadModelOptions();
    void resetFilters();

    HistoryService *m_historyService = nullptr;
    ReportService *m_reportService = nullptr;
    RelayTestProfileService *m_profileService = nullptr;
    TaskMetricService *m_metricService = nullptr;
    QQuickItem *m_view = nullptr;
    int m_page = 1;
    QHash<QString, QPointer<TaskMetricDialog>> m_detailDialogs;
};

#endif // HISTORYVIEW_H
