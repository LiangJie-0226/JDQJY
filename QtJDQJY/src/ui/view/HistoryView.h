/**
 * @file HistoryView.h
 * @brief 校验报告列表：按报告、型号、批次和开始时间范围查询。
 */
#ifndef HISTORYVIEW_H
#define HISTORYVIEW_H

#include <QHash>
#include <QPointer>
#include <QObject>
#include <functional>

class HistoryService;
class ReportService;
class RelayTestProfileService;
class TaskMetricService;
class TaskMetricDialog;
class QQuickItem;
class QUrl;
class QThread;
class QTimer;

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
    ~HistoryView() override;

public slots:
    /** @brief 按当前过滤条件刷新报告列表。 */
    void reload();

private slots:
    void onSearchClicked();
    void onResetClicked();
    void onPageChanged(int page);
    void openDetail(const QString &subTaskId);
    void exportReport(const QString &subTaskId, const QUrl &url);
    void deleteBatch(const QString &batchId);
    /** @brief 异步生成所属完整批次的归档副本。 */
    void createArchive(const QString &subTaskId, const QUrl &url);
    void relocateArchive(const QString &subTaskId, const QUrl &url);
    void relinkArchive(const QString &subTaskId, const QUrl &url);
    void scheduleArchive();
    void previewArchiveBatch(const QString &batchId);
    void archiveBatch(const QString &batchId);
    void openBatchArchive(const QString &batchId);
    void backupArchive(const QString &path, const QUrl &url);
    /** @brief 校验归档并展示其中的报告目录。 */
    void openArchive(const QUrl &url);
    void archiveDetail(const QString &path, const QString &subTaskId);
    void archiveExport(const QString &path, const QString &subTaskId, const QUrl &url);

private:
    bool startReadTask(const QString &message, std::function<void()> work,
                       std::function<void()> completed);
    void startReportExport(const QString &subTaskId, const QUrl &url, const QString &archivePath);
    void buildUi(QQuickItem *page);
    void reloadModelOptions();
    bool archiveLocations(QString *directory, QString *backupDirectory, QString *error) const;
    void resetFilters();
    void startArchive(const QString &subTaskId, const QUrl &url, bool relocate,
                      const QString &backupPath = QString());

    HistoryService *m_historyService = nullptr;
    ReportService *m_reportService = nullptr;
    RelayTestProfileService *m_profileService = nullptr;
    TaskMetricService *m_metricService = nullptr;
    QPointer<QQuickItem> m_view;
    int m_page = 1;
    QHash<QString, QPointer<TaskMetricDialog>> m_detailDialogs;
    QPointer<QThread> m_archiveThread;
    QTimer *m_archiveTimer = nullptr;
};

#endif // HISTORYVIEW_H
