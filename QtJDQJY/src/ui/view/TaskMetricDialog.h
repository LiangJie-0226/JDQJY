/**
 * @file TaskMetricDialog.h
 * @brief 当前工位任务指标计算详情弹框。
 *
 * 本弹框只读取业务层已经写入数据库的工程量结果，不接触BACP报文和原始
 * 字节流。任务执行期间使用定时刷新展示最新计算值，任务尚未产生结果时
 * 展示配置快照中的指标、阈值和计算方法。
 */
#ifndef TASKMETRICDIALOG_H
#define TASKMETRICDIALOG_H

#include <QDialog>

#include "model/RelayTestProfile.h"

class QLabel;
class QTableWidget;
class QTimer;
class MeasureRecord;

/** @brief 展示单个工位当前任务指标明细的只读窗口。 */
class TaskMetricDialog final : public QDialog
{
    Q_OBJECT

public:
    /**
     * @brief 创建任务指标详情弹框。
     * @param slot 零基工位编号。
     * @param taskId 当前BACP任务号；0表示尚未启动任务。
     * @param subTaskId 当前任务数据库子任务ID；为空时仅展示配置指标。
     * @param profile 当前工位启动时冻结的指标和阈值快照。
     * @param running true表示任务仍在执行，弹框将周期刷新数据库结果。
     * @param parent 父窗口指针。
     */
    explicit TaskMetricDialog(int slot,
                              quint32 taskId,
                              const QString &subTaskId,
                              const RelayTestProfile &profile,
                              bool running,
                              QWidget *parent = nullptr);

private:
    /** @brief 创建标题摘要、指标表格和关闭按钮。 */
    void buildUi();

    /** @brief 从当前子任务重新读取指标记录并刷新表格。 */
    void reloadRecords();

    /** @brief 使用数据库规则和当前实测记录刷新全局及通道指标区域。 */
    void showMetrics(const QList<class MeasureRecord> &records);

    int m_slot = -1;                    ///< 零基工位编号。
    quint32 m_taskId = 0U;              ///< BACP任务流水号。
    QString m_subTaskId;                ///< 指标记录所属数据库子任务ID。
    RelayTestProfile m_profile;         ///< 启动时冻结的指标阈值快照。
    bool m_running = false;              ///< 是否需要持续刷新执行中数据。
    QLabel *m_summaryLabel = nullptr;    ///< 任务号、记录数和判定统计摘要。
    QTableWidget *m_globalTable = nullptr; ///< 顶部全局指标及当前值表格。
    QTableWidget *m_channelTable = nullptr; ///< 下方NC/NO等通道指标明细表格。
    QTimer *m_refreshTimer = nullptr;    ///< 执行期间的数据库刷新定时器。
};

#endif // TASKMETRICDIALOG_H
