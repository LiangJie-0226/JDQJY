/**
 * @file HistoryService.h
 * @brief 历史记录业务服务（基于 calib_task / sub_task 新任务表）。
 */
#ifndef HISTORYSERVICE_H
#define HISTORYSERVICE_H

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>

/** @brief 历史查询条件。 */
struct HistoryQuery {
    QString dutSn;          ///< 被测继电器 SN（匹配 sub_task.relay_sn）。
    QString dutLot;         ///< 批次/任务号（匹配 calib_task.task_no）。
    QString reportNo;       ///< 固定报告编号。
    QString modelKeyword;   ///< 型号编码或名称。
    QString testCaseKeyword;///< 案例名称或版本。
    QDateTime from;         ///< 开始时间下限。
    QDateTime to;           ///< 开始时间上限。
    QString result;         ///< PASS / FAIL / ABORTED / 空 = 全部。
    int page = 1;
    int pageSize = 20;
};

/** @brief 历史列表行：一个 sub_task 对应一只被测继电器。 */
struct HistoryRecord {
    bool archived = false; ///< 主库是否登记了批次归档。
    QString subTaskId;      ///< sub_task UUID。
    QString calibTaskId;    ///< calib_task UUID。
    QString taskNo;         ///< 批次任务号。
    QString reportNo;       ///< 固定报告编号。
    QString relayModel;     ///< 型号快照。
    int relayTemplateId = -1;
    QString modelCode;
    QString modelName;
    QString modelCodeSnapshot;
    QString modelNameSnapshot;
    int testCaseId = -1;
    QString testCaseName;
    QString testCaseVersion;
    QString testCaseNameSnapshot;
    QString testCaseVersionSnapshot;
    QString operatorName;   ///< 操作员。
    QString relaySn;        ///< 被测继电器 SN。
    int slot = -1;          ///< 0 基槽位。
    QString result;         ///< PENDING / PASS / FAIL / ABORTED。
    QString calibStatus;
    int plannedCycleCount = 1;
    int completedCycleCount = 0;
    int passCount = 0;
    int failCount = 0;
    QDateTime startedAt;
    QDateTime finishedAt;
};

/**
 * @brief 历史记录业务服务。
 *
 * 面向校验报告页，统一转发 SubTaskRepo 的批次联表查询；UI 不直接访问持久层。
 */
class HistoryService : public QObject
{
    Q_OBJECT
public:
    explicit HistoryService(QObject *parent = nullptr);

    /** @brief 按条件分页查询历史记录（按开始时间降序）。 */
    QList<HistoryRecord> search(const HistoryQuery &q, bool byBatch = false) const;

    /** @brief 同条件下总记录数。 */
    int totalCount(const HistoryQuery &q, bool byBatch = false) const;

    /** @brief 按 sub_task UUID 取单条历史记录。 */
    bool recordById(const QString &subTaskId, HistoryRecord *out) const;

    /**
     * @brief 删除一条历史记录及其全部关联数据。
     *
     * 级联范围：sub_task 本行、其全部 measure_record 测量记录和
     * sub_task_metric_rule 判定规则快照；若所属批次再无其他子任务，
     * 一并删除 calib_task 批次记录。
     * @param subTaskId 子任务UUID。
     * @param errorText 失败时返回可显示的中文原因，可为空。
     * @return 删除成功返回true；记录不存在或删除失败返回false。
     */
    bool deleteBatch(const QString &batchId, QString *errorText = nullptr,
                     QStringList *deletedReports = nullptr);
    bool deleteRecord(const QString &subTaskId, QString *errorText = nullptr);
};

#endif // HISTORYSERVICE_H
