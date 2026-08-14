/**
 * @file CalibTaskRepo.cpp
 * @brief calib_task 批次任务持久化实现。
 */
#include "CalibTaskRepo.h"

#include "model/CalibTask.h"
#include "persist/DaoHelper.h"
#include "persist/Database.h"

#include <QDateTime>
#include <QSqlQuery>
#include <QUuid>

/**
 * @brief 插入批次主任务，并在缺少标识时生成UUID和人读任务号。
 */
bool CalibTaskRepo::insert(CalibTask *task)
{
    if (!task)
        return false;

    if (task->id().isEmpty())
        task->setId(QUuid::createUuid().toString(QUuid::WithoutBraces));
    if (task->taskNo().isEmpty()) {
        task->setTaskNo(
            QStringLiteral("JDQ-%1-%2")
                .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMddHHmmsszzz")),
                     task->id().left(8).toUpper()));
    }

    return DaoHelper::execUpdate(
        Database::instance(),
        "INSERT INTO calib_task"
        " (calib_task_id, task_no, relay_template_id, relay_model, test_case_id,"
        "  operator, cycle_count, start_time, status, created_at, updated_at)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP, CURRENT_TIMESTAMP)",
        {task->id(),
         task->taskNo(),
         DaoHelper::nullIfNeg(task->relayTemplateId()),
         task->relayModel(),
         DaoHelper::nullIfNeg(task->testCaseId()),
         task->operatorName(),
         task->cycleCount(),
         DaoHelper::nullIfInvalid(task->startTime()),
         task->status()});
}

/**
 * @brief 完成批次任务并写入汇总计数与结束时间。
 */
bool CalibTaskRepo::markFinished(const QString &taskId,
                                 int passCount,
                                 int failCount)
{
    if (taskId.isEmpty() || passCount < 0 || failCount < 0)
        return false;
    return DaoHelper::execUpdate(
        Database::instance(),
        "UPDATE calib_task SET status='COMPLETED', progress=100, pass_count=?,"
        " fail_count=?, end_time=CURRENT_TIMESTAMP, updated_at=CURRENT_TIMESTAMP"
        " WHERE calib_task_id=? AND status IN ('PENDING','RUNNING')",
        {passCount, failCount, taskId});
}

/**
 * @brief 中止批次任务并记录结束时间，已完成任务不会被覆盖。
 */
bool CalibTaskRepo::markAborted(const QString &taskId)
{
    if (taskId.isEmpty())
        return false;
    return DaoHelper::execUpdate(
        Database::instance(),
        "UPDATE calib_task SET status='ABORTED', end_time=CURRENT_TIMESTAMP,"
        " updated_at=CURRENT_TIMESTAMP"
        " WHERE calib_task_id=? AND status IN ('PENDING','RUNNING')",
        {taskId});
}

/**
 * @brief 从sub_task实时汇总批次状态，只有全部卡槽结束后才闭合主任务。
 */
bool CalibTaskRepo::refreshSummary(const QString &taskId)
{
    if (taskId.isEmpty())
        return false;

    QSqlQuery query = Database::instance()->prepare(
        "SELECT COUNT(*),"
        " SUM(CASE WHEN result='PASS' THEN 1 ELSE 0 END),"
        " SUM(CASE WHEN result IN ('FAIL','ABORTED') THEN 1 ELSE 0 END),"
        " SUM(CASE WHEN result='PENDING' THEN 1 ELSE 0 END),"
        " SUM(CASE WHEN result='ABORTED' THEN 1 ELSE 0 END)"
        " FROM sub_task WHERE calib_task_id=?");
    query.addBindValue(taskId);
    if (!query.exec() || !query.next())
        return false;

    const int total = query.value(0).toInt();
    const int passed = query.value(1).toInt();
    const int failed = query.value(2).toInt();
    const int pending = query.value(3).toInt();
    const int aborted = query.value(4).toInt();
    if (total <= 0)
        return false;

    const int completed = total - pending;
    const int progress = completed * 100 / total;
    QString status = QStringLiteral("RUNNING");
    if (pending == 0)
        status = aborted == total ? QStringLiteral("ABORTED")
                                  : QStringLiteral("COMPLETED");

    return DaoHelper::execUpdate(
        Database::instance(),
        "UPDATE calib_task SET pass_count=?, fail_count=?, progress=?, status=?,"
        " end_time=CASE WHEN ?=0 THEN CURRENT_TIMESTAMP ELSE end_time END,"
        " updated_at=CURRENT_TIMESTAMP WHERE calib_task_id=?",
        {passed, failed, progress, status, pending, taskId});
}

bool CalibTaskRepo::recoverInterruptedTasks()
{
    const bool subtasksUpdated = DaoHelper::execUpdate(
        Database::instance(),
        "UPDATE sub_task SET result='ABORTED', finished_at=CURRENT_TIMESTAMP"
        " WHERE result='PENDING'",
        {});
    const bool tasksUpdated = DaoHelper::execUpdate(
        Database::instance(),
        "UPDATE calib_task SET status='ABORTED', end_time=CURRENT_TIMESTAMP"
        " WHERE status IN ('PENDING','RUNNING')",
        {});
    return subtasksUpdated && tasksUpdated;
}
