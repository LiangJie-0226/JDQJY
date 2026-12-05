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
#include <QStringList>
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
        auto *db = Database::instance();
        const QString day = QDate::currentDate().toString(QStringLiteral("yyyyMMdd"));
        const QString prefix = QStringLiteral("JDQ-") + day + QLatin1Char('-');
        // 单条 SQL 分配流水号。删除或归档历史任务后仍保留当天的最大编号。
        auto sequence = db->prepare(
            "INSERT INTO task_daily_sequence(day,last_number) "
            "VALUES (?,(SELECT COALESCE(MAX(CAST(substr(task_no,14) AS INTEGER)),0)+1 "
            "FROM calib_task WHERE task_no GLOB ? "
            "AND substr(task_no,14) NOT GLOB '*[^0-9]*')) "
            "ON CONFLICT(day) DO UPDATE SET last_number=MAX(last_number+1,excluded.last_number) "
            "RETURNING last_number");
        sequence.addBindValue(day);
        sequence.addBindValue(prefix + QStringLiteral("[0-9][0-9][0-9]*"));
        if (!sequence.exec() || !sequence.next())
            return false;
        const qlonglong number = sequence.value(0).toLongLong();
        sequence.finish();
        task->setTaskNo(prefix + QStringLiteral("%1").arg(number, 3, 10, QLatin1Char('0')));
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
 * @brief 批次任务从待执行推进到执行中。
 *
 * 仅在当前状态为 PENDING 时生效，避免把 COMPLETED/ABORTED 拉回运行态。
 */
bool CalibTaskRepo::markRunning(const QString &taskId)
{
    if (taskId.isEmpty())
        return false;
    return DaoHelper::execUpdate(
        Database::instance(),
        "UPDATE calib_task SET status='RUNNING', updated_at=CURRENT_TIMESTAMP"
        " WHERE calib_task_id=? AND status='PENDING'",
        {taskId});
}

/**
 * @brief 删除已没有任何子任务的批次记录，避免历史页遗留空批次。
 */
bool CalibTaskRepo::deleteIfEmpty(const QString &taskId)
{
    if (taskId.isEmpty())
        return false;
    return DaoHelper::execUpdate(
        Database::instance(),
        "DELETE FROM calib_task WHERE calib_task_id=?"
        " AND NOT EXISTS (SELECT 1 FROM sub_task WHERE calib_task_id=?)",
        {taskId, taskId});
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

    QString currentStatus;
    QSqlQuery statusQuery = Database::instance()->prepare(
        "SELECT status FROM calib_task WHERE calib_task_id=?");
    statusQuery.addBindValue(taskId);
    if (statusQuery.exec() && statusQuery.next())
        currentStatus = statusQuery.value(0).toString();

    const int completed = total - pending;
    const int progress = completed * 100 / total;
    QString status = QStringLiteral("RUNNING");
    if (pending == 0)
        status = aborted == total ? QStringLiteral("ABORTED")
                                  : QStringLiteral("COMPLETED");
    else if (currentStatus == QStringLiteral("PENDING"))
        /* 还有卡槽未启动时保持待执行，避免汇总把准备中的批次误写成执行中。 */
        status = QStringLiteral("PENDING");

    return DaoHelper::execUpdate(
        Database::instance(),
        "UPDATE calib_task SET pass_count=?, fail_count=?, progress=?, status=?,"
        " end_time=CASE WHEN ?=0 THEN CURRENT_TIMESTAMP ELSE end_time END,"
        " updated_at=CURRENT_TIMESTAMP WHERE calib_task_id=?",
        {passed, failed, progress, status, pending, taskId});
}

bool CalibTaskRepo::recoverInterruptedTasks()
{
    auto *db = Database::instance();
    if (!db->transaction())
        return false;

    // 已下发协议任务必须保留，待连接后按板卡任务身份核对接管。
    // 未下发的准备任务无法在板卡侧继续，才在启动时中止。
    QStringList taskIds;
    auto query = db->exec("SELECT calib_task_id FROM calib_task WHERE status IN ('PENDING','RUNNING')");
    if (query.lastError().isValid()) {
        db->rollback();
        return false;
    }
    while (query.next())
        taskIds.append(query.value(0).toString());
    query.finish();
    bool ok = DaoHelper::execUpdate(db,
        "UPDATE sub_task SET result='ABORTED', finished_at=CURRENT_TIMESTAMP"
        " WHERE result='PENDING' AND COALESCE(protocol_task_id,0)=0", {});
    for (const auto &taskId : taskIds) {
        if (!ok)
            break;
        auto count = db->prepare("SELECT COUNT(*) FROM sub_task WHERE calib_task_id=?");
        count.addBindValue(taskId);
        ok = count.exec() && count.next();
        if (ok)
            ok = count.value(0).toInt() > 0 ? refreshSummary(taskId) : markAborted(taskId);
    }
    if (!ok || !db->commit()) {
        db->rollback();
        return false;
    }
    return true;
}
