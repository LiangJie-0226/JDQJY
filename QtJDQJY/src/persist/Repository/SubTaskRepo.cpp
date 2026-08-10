/**
 * @file SubTaskRepo.cpp
 * @brief SubTaskRepo 实现：sub_task 表 CRUD（含槽位 slot）。
 *
 * Author : LiangJie
 * Created: 2026-08-08
 */
#include "SubTaskRepo.h"
#include "model/SubTask.h"
#include "persist/Database.h"

#include <QSqlQuery>
#include <QSqlRecord>
#include <QVariant>
#include <QDateTime>
#include <QUuid>

QString SubTaskRepo::insert(SubTask *task)
{
    if (!task) return QString();
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    task->setId(id);
    if (!task->createdAt().isValid()) task->setCreatedAt(QDateTime::currentDateTime());
    // 说明：sub_task.calib_task_id 为外键，关联 calib_task.calib_task_id。
    // 调用方（TaskExecuteView）以 TestPlan.lotNumber 作为关联键传入；
    // 当前 SQLite 默认关闭外键强制，可正常写入。若后续开启 PRAGMA foreign_keys
    // 或 TestPlan 持有真实 calib_task UUID，应改为写入对应主键值。

    auto q = Database::instance()->prepare(R"(
        INSERT INTO sub_task
        (sub_task_id, calib_task_id, test_case_id, relay_sn, slot,
         cycle_count, pass_count, fail_count, result, fail_items,
         started_at, finished_at, created_at)
        VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?)
    )");
    q.addBindValue(id);
    q.addBindValue(task->calibTaskId());
    q.addBindValue(task->testCaseId() < 0 ? QVariant(QVariant::Invalid)
                                          : QVariant(task->testCaseId()));
    q.addBindValue(task->relaySn());
    q.addBindValue(task->slot());
    q.addBindValue(task->cycleCount());
    q.addBindValue(task->passCount());
    q.addBindValue(task->failCount());
    q.addBindValue(task->result());
    q.addBindValue(task->failItems());
    q.addBindValue(task->startedAt().isValid() ? QVariant(task->startedAt())
                                               : QVariant(QVariant::Invalid));
    q.addBindValue(task->finishedAt().isValid() ? QVariant(task->finishedAt())
                                                : QVariant(QVariant::Invalid));
    q.addBindValue(task->createdAt());
    if (!q.exec()) return QString();
    return id;
}

bool SubTaskRepo::update(SubTask *task)
{
    if (!task || task->id().isEmpty()) return false;
    auto q = Database::instance()->prepare(R"(
        UPDATE sub_task SET
            calib_task_id = ?, test_case_id = ?, relay_sn = ?, slot = ?,
            cycle_count = ?, pass_count = ?, fail_count = ?, result = ?,
            fail_items = ?, started_at = ?, finished_at = ?
        WHERE sub_task_id = ?
    )");
    q.addBindValue(task->calibTaskId());
    q.addBindValue(task->testCaseId() < 0 ? QVariant(QVariant::Invalid)
                                          : QVariant(task->testCaseId()));
    q.addBindValue(task->relaySn());
    q.addBindValue(task->slot());
    q.addBindValue(task->cycleCount());
    q.addBindValue(task->passCount());
    q.addBindValue(task->failCount());
    q.addBindValue(task->result());
    q.addBindValue(task->failItems());
    q.addBindValue(task->startedAt().isValid() ? QVariant(task->startedAt())
                                               : QVariant(QVariant::Invalid));
    q.addBindValue(task->finishedAt().isValid() ? QVariant(task->finishedAt())
                                                : QVariant(QVariant::Invalid));
    q.addBindValue(task->id());
    return q.exec();
}

bool SubTaskRepo::getById(const QString &id, SubTask *out)
{
    if (!out || id.isEmpty()) return false;
    auto q = Database::instance()->prepare(
        "SELECT * FROM sub_task WHERE sub_task_id = ?");
    q.addBindValue(id);
    if (!q.exec() || !q.next()) return false;
    out->setId(id);
    out->setCalibTaskId(q.value("calib_task_id").toString());
    out->setTestCaseId(q.value("test_case_id").isNull()
                           ? -1 : q.value("test_case_id").toInt());
    out->setRelaySn(q.value("relay_sn").toString());
    out->setSlot(q.value("slot").toInt());
    out->setCycleCount(q.value("cycle_count").toInt());
    out->setPassCount(q.value("pass_count").toInt());
    out->setFailCount(q.value("fail_count").toInt());
    out->setResult(q.value("result").toString());
    out->setFailItems(q.value("fail_items").toInt());
    out->setStartedAt(q.value("started_at").toDateTime());
    out->setFinishedAt(q.value("finished_at").toDateTime());
    out->setCreatedAt(q.value("created_at").toDateTime());
    return true;
}

bool SubTaskRepo::markFinished(const QString &id, const QString &result,
                               int passCount, int failCount, int failItems)
{
    if (id.isEmpty()) return false;
    auto q = Database::instance()->prepare(R"(
        UPDATE sub_task SET
            result = ?, pass_count = ?, fail_count = ?, fail_items = ?,
            finished_at = CURRENT_TIMESTAMP
        WHERE sub_task_id = ?
    )");
    q.addBindValue(result);
    q.addBindValue(passCount);
    q.addBindValue(failCount);
    q.addBindValue(failItems);
    q.addBindValue(id);
    return q.exec();
}

QStringList SubTaskRepo::idsBySlot(int slot)
{
    QStringList ids;
    auto q = Database::instance()->prepare(
        "SELECT sub_task_id FROM sub_task WHERE slot = ? ORDER BY created_at");
    q.addBindValue(slot);
    if (q.exec()) while (q.next()) ids.append(q.value(0).toString());
    return ids;
}

bool SubTaskRepo::hasPending(int calibTaskId, int slot)
{
    auto q = Database::instance()->prepare(R"(
        SELECT 1 FROM sub_task
        WHERE calib_task_id = ? AND slot = ? AND result = 'PENDING' LIMIT 1
    )");
    q.addBindValue(calibTaskId);
    q.addBindValue(slot);
    return q.exec() && q.next();
}
