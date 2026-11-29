/**
 * @file SubTaskRepo.h
 * @brief sub_task 表数据访问对象（含槽位）。
 *
 * Author : LiangJie
 * Created: 2026-08-08
 */
#ifndef SUBTASKREPO_H
#define SUBTASKREPO_H
#include <QDateTime>
#include <QList>
#include <QString>
class Database;
#include <QStringList>

class SubTask;
class QSqlQuery;

/** @brief 历史/报告页使用的子任务行快照，附带批次信息。 */
struct SubTaskHistoryRow
{
    QString subTaskId;          ///< sub_task UUID。
    QString calibTaskId;        ///< 所属批次 calib_task UUID。
    bool archived = false;     ///< 分页查询附带的归档登记状态。
    QString reportNo;           ///< 固定报告编号。
    QString taskNo;             ///< calib_task 人读任务号。
    QString relayModel;         ///< calib_task 型号快照。
    int relayTemplateId = -1;   ///< 当前型号主键。
    QString modelCode;          ///< 当前型号编码，删除后回退快照。
    QString modelName;          ///< 当前型号名称，删除后回退快照。
    QString modelCodeSnapshot;  ///< 执行时型号编码。
    QString modelNameSnapshot;  ///< 执行时型号名称。
    int testCaseId = -1;        ///< 当前案例主键。
    QString testCaseName;       ///< 当前案例名称，删除后回退快照。
    QString testCaseVersion;    ///< 当前案例版本，删除后回退快照。
    QString testCaseNameSnapshot;    ///< 执行时案例名称。
    QString testCaseVersionSnapshot; ///< 执行时案例版本。
    QString operatorName;       ///< calib_task 操作员。
    QString relaySn;            ///< sub_task 被测继电器序列号。
    int slot = -1;              ///< 0 基槽位。
    QString result;             ///< PENDING / PASS / FAIL / ABORTED。
    QString calibStatus;        ///< calib_task 状态 PENDING/RUNNING/COMPLETED/ABORTED。
    int plannedCycleCount = 1;  ///< 计划轮次数。
    int completedCycleCount = 0;///< 实际完成轮次数。
    int passCount = 0;          ///< 合格轮次数。
    int failCount = 0;          ///< 不合格轮次数。
    QDateTime startedAt;
    QDateTime finishedAt;
};

/**
 * @brief sub_task 表数据访问对象。
 *
 * 为服务层和工作台提供子任务查询、插入、更新及槽位追溯功能。
 * 本类型没有运行时实例和Qt信号，只负责数据库访问。
 */
class SubTaskRepo final
{
public:
    /**
     * @brief 创建并写入一条 sub_task（自动生成 UUID，写入 slot）。
     * @param task 子任务模型指针（不含 id，其他字段由调用方填充）。
     * @return 自动生成的 UUID 主键。
     */
    static QString insert(SubTask *task);

    /**
     * @brief MCU接受开始命令后记录子任务真实启动时间。
     * @param id 子任务UUID。
     * @return 成功更新记录返回true。
     */
    static bool markStarted(const QString &id);

    /**
     * @brief 按 sub_task_id 更新一条子任务记录（除 id 与 created_at 外全字段可覆盖）。
     * @param task 包含完整字段的 SubTask 对象。
     * @return 执行成功返回 true。
     */
    static bool update(SubTask *task);

    /**
     * @brief 按 UUID 查询单条子任务记录。
     * @param id  目标 sub_task_id。
     * @param out 输出参数，填充查询结果。
     * @return 查到时返回 true 并填充 out；未查到返回 false。
     */
    static bool findById(const QString &id, SubTask *out);

    /** @brief 按 DUT SN / 任务号 / 时间 / 结果分页查询历史行（含 calib_task 批次信息）。 */
    static QList<SubTaskHistoryRow> findHistoryPage(
        const QString &relaySn,
        const QString &taskNo,
        const QString &reportNo,
        const QString &modelKeyword,
        const QString &testCaseKeyword,
        const QDateTime &from,
        const QDateTime &to,
        const QString &result,
        int offset,
        int limit, bool byBatch = false);

    /** @brief 与 findHistoryPage 相同筛选条件下的总记录数。 */
    static int countHistory(
        const QString &relaySn,
        const QString &taskNo,
        const QString &reportNo,
        const QString &modelKeyword,
        const QString &testCaseKeyword,
        const QDateTime &from,
        const QDateTime &to,
        const QString &result, bool byBatch = false);

    /** @brief 按子任务 UUID 查询历史行；未找到返回 false。 */
    static bool findHistoryById(const QString &subTaskId,
                                SubTaskHistoryRow *out, Database *source = nullptr);

    /**
     * @brief 删除一条 sub_task 记录。
     *
     * measure_record 与 sub_task_metric_rule 通过外键 ON DELETE CASCADE
     * 同步清除，调用方无需按表逐条删除。
     * @param subTaskId 子任务UUID。
     * @return 成功删除返回true；参数为空或SQL失败返回false。
     */
    static bool removeById(const QString &subTaskId);

    /**
     * @brief 标记子任务完成并写入结果与时间。
     * @param id        子任务 UUID。
     * @param result    最终判定："PASS" / "FAIL"。
     * @param passCount 通过次数。
     * @param failCount 失败次数。
     * @param failItems 不合格指标位掩码。
     * @return 写入成功返回 true。
     */
    static bool markFinished(const QString &id, const QString &result,
                             int passCount, int failCount, int failItems);

    /**
     * @brief 按槽位查询某批次的子任务 id 列表（用于测试完成后追溯/导出）。
     * @param slot 零基设备槽位。
     * @return 该槽位对应的子任务 UUID 列表。
     */
    static QStringList idsBySlot(int slot);

    /**
     * @brief 检查某批次下是否存在指定槽位的未完成任务。
     * @param calibTaskId 批次/校准任务 ID。
     * @param slot        零基设备槽位。
     * @return 存在未完成任务返回 true。
     */
    static bool hasPending(const QString &calibTaskId, int slot);

    /**
     * @brief 将尚未完成的子任务标记为中止。
     * @param id 子任务UUID。
     * @return 成功更新一行返回true，否则返回false。
     */
    static bool markAborted(const QString &id);
};

#endif // SUBTASKREPO_H
