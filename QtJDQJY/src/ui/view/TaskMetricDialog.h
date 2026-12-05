/** @file TaskMetricDialog.h @brief 工位和历史报告共用的测量详情窗口。 */
#ifndef TASKMETRICDIALOG_H
#define TASKMETRICDIALOG_H

#include <QQuickView>
#include <QHash>
#include <QMap>
#include "MetricRoundModel.h"

#include "service/TaskMetricService.h"

class QTimer;
class QShowEvent;
class QEvent;

/** @brief 展示单个工位每轮线圈与触点指标的只读单页窗口。 */
class TaskMetricDialog final : public QQuickView
{
    Q_OBJECT

public:
    /**
     * @brief 创建任务详情弹框。
     * @param subTaskId 当前任务数据库子任务ID；为空时仅展示配置指标。
     * @param service 指标详情读取服务，不接管所有权。
     * @param running true表示任务仍在执行，弹框将周期刷新数据库结果。
     * @param parent 父窗口指针。
     */
    explicit TaskMetricDialog(TaskMetricService *service,
                              const QString &subTaskId,
                              bool running,
                              QWindow *parent = nullptr,
                              const QString &archivePath = QString());

    /**
     * @brief 任务执行中转发STATE_CHANGED事件，刷新顶部实时进度文本。
     * @param state MCU状态码（1～8执行中，9完成，10故障）。
     * @param stepOrder 当前执行的计划步骤号。
     * @param cycleIndex 当前循环轮次。
     * @param progressPermille 任务进度千分比。
     */
    void updateLiveState(quint8 state,
                         quint8 stepOrder,
                         quint16 cycleIndex,
                         quint16 progressPermille);

protected:
    void showEvent(QShowEvent *event) override;
    bool event(QEvent *event) override;

private slots:
    void openReports();

private:
    void reloadRecords();
    void loadHistory();
    void renderSnapshot(const QMap<int, QVariantList> *preparedRounds = nullptr);
    void updateRoundView(const QMap<int, QVariantList> &cycles, bool rebuild);

    TaskMetricService *m_service = nullptr;
    QString m_subTaskId;
    bool m_running = false;
    int m_liveCompletedRounds = 0; ///< 状态帧的已完成轮次，与工作台使用相同口径。
    int m_lastRecordCount = -1;
    int m_lastContactGroups = -1;
    QMap<int, QList<MeasureRecord>> m_cycleRecords;
    MetricRoundModel m_roundModel{this};
    TaskMetricSnapshot m_snapshot; ///< 窗口独占快照，运行中只读取新增记录。
    QString m_archivePath;
    bool m_deleteOnClose = false;
    bool m_initialPlacementDone = false;
    QTimer *m_refreshTimer = nullptr;

};

#endif // TASKMETRICDIALOG_H
