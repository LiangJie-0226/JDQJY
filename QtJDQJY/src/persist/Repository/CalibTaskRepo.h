/**
 * @file CalibTaskRepo.h
 * @brief calib_task 批次任务持久化接口。
 */
#ifndef CALIBTASKREPO_H
#define CALIBTASKREPO_H

#include <QString>

class CalibTask;

/** @brief 负责批次任务主表写入，避免 UI 直接拼接 SQL。 */
class CalibTaskRepo final
{
public:
    /**
     * @brief 插入批次任务。
     * @param task 待保存任务；成功后保证id与taskNo均为有效值。
     * @return 插入成功返回true。
     */
    static bool insert(CalibTask *task);

    /**
     * @brief 将批次任务标记为完成并保存继电器级通过/失败数量。
     * @param taskId 批次任务UUID。
     * @param passCount 合格继电器数量。
     * @param failCount 不合格继电器数量。
     * @return 成功执行更新返回true。
     */
    static bool markFinished(const QString &taskId, int passCount, int failCount);

    /**
     * @brief 将批次任务标记为中止。
     * @param taskId 批次任务UUID。
     * @return 成功执行更新返回true。
     */
    static bool markAborted(const QString &taskId);

    /**
     * @brief 把待执行批次推进为执行中；已完成/已中止批次不受影响。
     * @param taskId 批次任务UUID。
     * @return 成功执行更新返回true。
     */
    static bool markRunning(const QString &taskId);

    /**
     * @brief 删除已没有任何子任务的批次记录。
     * @param taskId 批次任务UUID。
     * @return 成功执行删除返回true（无匹配行也返回true）。
     */
    static bool deleteIfEmpty(const QString &taskId);

    /**
     * @brief 根据全部子任务重新计算批次进度、通过数、失败数和结束状态。
     * @param taskId 批次任务UUID。
     * @return 查询和更新均成功返回true。
     */
    static bool refreshSummary(const QString &taskId);

    /** @brief 启动时把残留 PENDING/RUNNING 任务统一标记为 ABORTED。 */
    static bool recoverInterruptedTasks();

private:
    CalibTaskRepo() = delete;
};

#endif // CALIBTASKREPO_H
