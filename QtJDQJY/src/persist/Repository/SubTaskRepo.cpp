/**
 * @file SubTaskRepo.cpp
 * @brief SubTaskRepo 实现：sub_task 表 CRUD（含槽位 slot）。
 *
 * Author : LiangJie
 * Created: 2026-08-08
 */
#include "SubTaskRepo.h"
#include "model/SubTask.h"
#include "persist/DaoHelper.h"
#include "persist/Database.h"

#include <QSqlQuery>
#include <QRegularExpression>
#include <QSqlRecord>
#include <QVariant>
#include <QDateTime>
#include <QUuid>

// ========== 文件级 helper ==========
namespace {

// 只采用板卡确认并写入快照的进度，测量记录出现某个轮号时该轮可能仍未完成。
#define CONFIRMED_CYCLE_COUNT \
    "MIN(MAX(st.planned_cycle_count,st.cycle_count),MAX(st.cycle_count," \
    "COALESCE((SELECT completed_rounds FROM task_execution_snapshot " \
    "WHERE sub_task_id=st.sub_task_id),0)))"

// nullIfNeg / nullIfInvalid 见 persist/DaoHelper.h
using DaoHelper::nullIfNeg;
using DaoHelper::nullIfInvalid;

/**
 * @brief 从当前查询行填充 SubTask 对象字段（不负责 exec/next/建对象）。
 *
 * 用于 findById 等单行查询的复用，消除行内 setXxx 重复。
 */
void hydrateSubTask(const QSqlQuery &q, SubTask *out)
{
    out->setCalibTaskId(q.value("calib_task_id").toString());
    out->setReportNo(q.value("report_no").toString());
    out->setRelayTemplateId(q.value("relay_template_id").isNull()
                                ? -1 : q.value("relay_template_id").toInt());
    out->setTestCaseId(q.value("test_case_id").isNull()
                           ? -1 : q.value("test_case_id").toInt());
    out->setModelCodeSnapshot(q.value("model_code_snap").toString());
    out->setModelNameSnapshot(q.value("model_name_snap").toString());
    out->setTestCaseNameSnapshot(q.value("test_case_name_snap").toString());
    out->setTestCaseVersionSnapshot(q.value("test_case_version_snap").toString());
    out->setPlannedCycleCount(q.value("planned_cycle_count").toInt());
    out->setProtocolTaskId(q.value("protocol_task_id").toUInt());
    out->setRelaySn(q.value("relay_sn").toString());
    out->setSlot(q.value("slot").toInt());
    out->setCycleCount(q.value("cycle_count").toInt());
    out->setPassCount(q.value("pass_count").toInt());
    out->setFailCount(q.value("fail_count").toInt());
    out->setResult(q.value("result").toString());
    out->setFailItems(q.value("fail_items").toInt());
    out->setStartedAt(DaoHelper::storedDateTime(q.value("started_at")));
    out->setFinishedAt(DaoHelper::storedDateTime(q.value("finished_at")));
    out->setCreatedAt(q.value("created_at").toDateTime());
}

/** @brief 从历史查询结果行填充子任务历史快照。 */
void hydrateHistoryRow(const QSqlQuery &q, SubTaskHistoryRow *out)
{
    if (!out)
        return;
    const int archiveColumn = q.record().indexOf(QStringLiteral("archive_path"));
    out->archived = archiveColumn >= 0 && !q.value(archiveColumn).toString().isEmpty();
    out->subTaskId = q.value("sub_task_id").toString();
    out->calibTaskId = q.value("calib_task_id").toString();
    out->reportNo = q.value("report_no").toString();
    out->taskNo = q.value("task_no").toString();
    out->relayModel = q.value("relay_model").toString();
    out->relayTemplateId = q.value("relay_template_id").isNull()
        ? -1 : q.value("relay_template_id").toInt();
    out->modelCode = q.value("model_code").toString();
    out->modelName = q.value("model_name").toString();
    out->modelCodeSnapshot = q.value("model_code_snap").toString();
    out->modelNameSnapshot = q.value("model_name_snap").toString();
    out->testCaseId = q.value("test_case_id").isNull()
        ? -1 : q.value("test_case_id").toInt();
    out->testCaseName = q.value("test_case_name").toString();
    out->testCaseVersion = q.value("test_case_version").toString();
    out->testCaseNameSnapshot = q.value("test_case_name_snap").toString();
    out->testCaseVersionSnapshot = q.value("test_case_version_snap").toString();
    out->operatorName = q.value("operator_name").toString();
    out->relaySn = q.value("relay_sn").toString();
    out->slot = q.value("slot").toInt();
    out->result = q.value("result").toString();
    out->calibStatus = q.value("calib_status").toString();
    out->plannedCycleCount = q.value("planned_cycle_count").toInt();
    out->completedCycleCount = q.value("cycle_count").toInt();
    out->passCount = q.value("pass_count").toInt();
    out->failCount = q.value("fail_count").toInt();
    out->startedAt = DaoHelper::storedDateTime(q.value("started_at"));
    out->finishedAt = DaoHelper::storedDateTime(q.value("finished_at"));
}

/** @brief 构建历史查询 WHERE 片段，返回条件和绑定值。 */
struct HistoryWhereClause
{
    QStringList conds;
    QVariantList binds;
};

HistoryWhereClause buildHistoryWhere(const QString &relaySn,
                                     const QString &taskNo,
                                     const QString &reportNo,
                                     const QString &modelKeyword,
                                     const QString &testCaseKeyword,
                                     const QDateTime &from,
                                     const QDateTime &to,
                                     const QString &result)
{
    HistoryWhereClause clause;
    if (!relaySn.isEmpty()) {
        clause.conds << QStringLiteral("st.relay_sn LIKE ?");
        clause.binds << DaoHelper::likeOf(relaySn);
    }
    if (!taskNo.isEmpty()) {
        clause.conds << QStringLiteral("ct.task_no LIKE ?");
        clause.binds << DaoHelper::likeOf(taskNo);
    }
    if (!reportNo.isEmpty()) {
        clause.conds << QStringLiteral("(st.report_no LIKE ? OR ct.task_no LIKE ?)");
        const QString pattern = DaoHelper::likeOf(reportNo);
        clause.binds << pattern << pattern;
    }
    if (!modelKeyword.isEmpty()) {
        clause.conds << QStringLiteral(
            "(COALESCE(NULLIF(rt.code,''),NULLIF(st.model_code_snap,''),ct.relay_model) LIKE ? OR "
            " COALESCE(NULLIF(rt.model_name,''),NULLIF(st.model_name_snap,''),ct.relay_model) LIKE ?)");
        clause.binds << DaoHelper::likeOf(modelKeyword)
                     << DaoHelper::likeOf(modelKeyword);
    }
    if (!testCaseKeyword.isEmpty()) {
        clause.conds << QStringLiteral(
            "(COALESCE(NULLIF(tc.name,''),st.test_case_name_snap) LIKE ? OR "
            " COALESCE(NULLIF(tc.version,''),st.test_case_version_snap) LIKE ?)");
        clause.binds << DaoHelper::likeOf(testCaseKeyword)
                     << DaoHelper::likeOf(testCaseKeyword);
    }
    if (from.isValid() || to.isValid()) {
        /* 时间列两种文本并存，两侧统一换算成 UTC 文本后再比较。 */
        const QString started = DaoHelper::utcTextExpression(
            QStringLiteral("COALESCE(st.started_at,st.created_at)"));
        if (from.isValid()) {
            clause.conds << started + QStringLiteral(" >= ?");
            clause.binds << DaoHelper::utcText(from);
        }
        if (to.isValid()) {
            clause.conds << started + QStringLiteral(" <= ?");
            clause.binds << DaoHelper::utcText(to);
        }
    }
    if (!result.isEmpty()) {
        clause.conds << QStringLiteral("st.result = ?");
        clause.binds << result;
    }
    return clause;
}

} // namespace

// ========== SubTaskRepo 成员函数 ==========

/**
 * @brief 插入一条 sub_task 记录，自动生成 UUID 主键。
 * @param task 必填；calib_task_id / relay_sn / slot 为落库关键字段。
 * @return 成功返回 UUID 字符串，失败返回空 QString。
 *
 * 表映射：sub_task(sub_task_id, calib_task_id, test_case_id, protocol_task_id,
 *                relay_sn, slot,
 *                cycle_count, pass_count, fail_count, result, fail_items,
 *                started_at, finished_at, created_at)
 */
QString SubTaskRepo::insert(SubTask *task)
{
    if (!task) return QString();
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    task->setId(id);
    if (!task->createdAt().isValid()) task->setCreatedAt(QDateTime::currentDateTime());
    if (task->reportNo().isEmpty()) {
        auto parent = Database::instance()->prepare("SELECT task_no FROM calib_task WHERE calib_task_id=?");
        parent.addBindValue(task->calibTaskId());
        if (!parent.exec() || !parent.next())
            return {};
        const QString batchNo = parent.value(0).toString();
        if (QRegularExpression(QStringLiteral("^JDQ-[0-9]{8}-[0-9]{3,}$")).match(batchNo).hasMatch())
            task->setReportNo(QStringLiteral("%1-%2").arg(batchNo).arg(task->slot() + 1, 2, 10, QLatin1Char('0')));
        else
            task->setReportNo(QStringLiteral("RPT-%1-%2")
                                  .arg(task->createdAt().toString(QStringLiteral("yyyyMMdd-HHmmss")),
                                       id.left(8).toUpper()));
    }
    // sub_task.calib_task_id 是已启用的强制外键，调用方必须先建立 calib_task。

    auto q = Database::instance()->prepare(R"(
        INSERT INTO sub_task
        (sub_task_id, calib_task_id, report_no, relay_template_id, test_case_id,
         model_code_snap, model_name_snap, test_case_name_snap, test_case_version_snap,
         planned_cycle_count, protocol_task_id, relay_sn, slot,
         cycle_count, pass_count, fail_count, result, fail_items,
         started_at, finished_at, created_at)
        VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)
    )");
    q.addBindValue(id);
    q.addBindValue(task->calibTaskId());
    q.addBindValue(task->reportNo());
    q.addBindValue(nullIfNeg(task->relayTemplateId()));
    q.addBindValue(nullIfNeg(task->testCaseId()));
    /* Qt默认构造的QString是null；NOT NULL快照列需显式规范化为空文本。 */
    const auto nonNullText = [](const QString &value) {
        return value.isNull() ? QStringLiteral("") : value;
    };
    q.addBindValue(nonNullText(task->modelCodeSnapshot()));
    q.addBindValue(nonNullText(task->modelNameSnapshot()));
    q.addBindValue(nonNullText(task->testCaseNameSnapshot()));
    q.addBindValue(nonNullText(task->testCaseVersionSnapshot()));
    q.addBindValue(task->plannedCycleCount());
    q.addBindValue(task->protocolTaskId());
    q.addBindValue(task->relaySn());
    q.addBindValue(task->slot());
    q.addBindValue(task->cycleCount());
    q.addBindValue(task->passCount());
    q.addBindValue(task->failCount());
    q.addBindValue(task->result());
    q.addBindValue(task->failItems());
    q.addBindValue(nullIfInvalid(task->startedAt()));
    q.addBindValue(nullIfInvalid(task->finishedAt()));
    q.addBindValue(task->createdAt());
    if (!q.exec()) {
        DaoHelper::logQueryError(QStringLiteral("INSERT_SUB_TASK"), q.lastQuery(), q);
        return QString();
    }
    return id;
}

/**
 * @brief 按 sub_task_id 更新一条子任务记录（除 id 与 created_at 外全字段可覆盖）。
 * @param task 包含完整字段的 SubTask 对象。
 * @return 执行成功返回 true。
 */
bool SubTaskRepo::update(SubTask *task)
{
    if (!task || task->id().isEmpty()) return false;
    auto q = Database::instance()->prepare(R"(
        UPDATE sub_task SET
            calib_task_id = ?, report_no = ?, relay_template_id = ?, test_case_id = ?,
            model_code_snap = ?, model_name_snap = ?, test_case_name_snap = ?,
            test_case_version_snap = ?, planned_cycle_count = ?,
            protocol_task_id = ?, relay_sn = ?, slot = ?,
            cycle_count = ?, pass_count = ?, fail_count = ?, result = ?,
            fail_items = ?, started_at = ?, finished_at = ?
        WHERE sub_task_id = ?
    )");
    q.addBindValue(task->calibTaskId());
    q.addBindValue(task->reportNo());
    q.addBindValue(nullIfNeg(task->relayTemplateId()));
    q.addBindValue(nullIfNeg(task->testCaseId()));
    const auto nonNullText = [](const QString &value) {
        return value.isNull() ? QStringLiteral("") : value;
    };
    q.addBindValue(nonNullText(task->modelCodeSnapshot()));
    q.addBindValue(nonNullText(task->modelNameSnapshot()));
    q.addBindValue(nonNullText(task->testCaseNameSnapshot()));
    q.addBindValue(nonNullText(task->testCaseVersionSnapshot()));
    q.addBindValue(task->plannedCycleCount());
    q.addBindValue(task->protocolTaskId());
    q.addBindValue(task->relaySn());
    q.addBindValue(task->slot());
    q.addBindValue(task->cycleCount());
    q.addBindValue(task->passCount());
    q.addBindValue(task->failCount());
    q.addBindValue(task->result());
    q.addBindValue(task->failItems());
    q.addBindValue(nullIfInvalid(task->startedAt()));
    q.addBindValue(nullIfInvalid(task->finishedAt()));
    q.addBindValue(task->id());
    if (!q.exec()) {
        DaoHelper::logQueryError(QStringLiteral("UPDATE_SUB_TASK"), q.lastQuery(), q);
        return false;
    }
    return q.numRowsAffected() == 1;
}

/**
 * @brief 按 UUID 查询单条子任务记录。
 * @param id  目标 sub_task_id。
 * @param out 输出参数，填充查询结果。
 * @return 查到时返回 true 并填充 out；未查到返回 false。
 */
bool SubTaskRepo::findById(const QString &id, SubTask *out)
{
    if (!out || id.isEmpty()) return false;
    auto q = Database::instance()->prepare(
        "SELECT sub_task_id, calib_task_id, report_no, relay_template_id, test_case_id,"
        " model_code_snap, model_name_snap, test_case_name_snap, test_case_version_snap,"
        " planned_cycle_count, protocol_task_id, relay_sn, slot,"
        " cycle_count, pass_count, fail_count, result, fail_items,"
        " started_at, finished_at, created_at"
        " FROM sub_task WHERE sub_task_id = ?");
    q.addBindValue(id);
    if (!q.exec()) {
        DaoHelper::logQueryError(QStringLiteral("FIND_SUB_TASK"), q.lastQuery(), q);
        return false;
    }
    if (!q.next())
        return false;
    out->setId(id);
    hydrateSubTask(q, out);
    return true;
}

QList<SubTaskHistoryRow> SubTaskRepo::findHistoryPage(
    const QString &relaySn,
    const QString &taskNo,
    const QString &reportNo,
    const QString &modelKeyword,
    const QString &testCaseKeyword,
    const QDateTime &from,
    const QDateTime &to,
    const QString &result,
    int offset,
    int limit, bool byBatch)
{
    const auto clause = buildHistoryWhere(relaySn, taskNo, reportNo,
                                          modelKeyword, testCaseKeyword,
                                          from, to, result);
    QString sql = QStringLiteral(
        "SELECT st.sub_task_id,st.calib_task_id,st.report_no,ct.task_no,ct.relay_model,"
        " st.relay_template_id,"
        " COALESCE(NULLIF(rt.code,''),NULLIF(st.model_code_snap,''),ct.relay_model) AS model_code,"
        " COALESCE(NULLIF(rt.model_name,''),NULLIF(st.model_name_snap,''),ct.relay_model) AS model_name,"
        " st.model_code_snap,st.model_name_snap,st.test_case_id,"
        " COALESCE(NULLIF(tc.name,''),st.test_case_name_snap) AS test_case_name,"
        " COALESCE(NULLIF(tc.version,''),st.test_case_version_snap) AS test_case_version,"
        " st.test_case_name_snap,st.test_case_version_snap,"
        " ct.operator AS operator_name,st.relay_sn,st.slot,st.result,"
        " ct.status AS calib_status,"
        " st.planned_cycle_count," CONFIRMED_CYCLE_COUNT " AS cycle_count,st.pass_count,st.fail_count,"
        " st.started_at,st.finished_at,COALESCE(ab.archive_path,'') AS archive_path"
        " FROM sub_task AS st"
        " JOIN calib_task AS ct ON ct.calib_task_id=st.calib_task_id"
        " LEFT JOIN relay_template AS rt ON rt.relay_template_id=st.relay_template_id"
        " LEFT JOIN test_case AS tc ON tc.test_case_id=st.test_case_id"
        " LEFT JOIN archive_batch AS ab ON ab.batch_id=st.calib_task_id");
    const QString batchOrder = QStringLiteral("COALESCE(%1,%2) DESC, ct.calib_task_id DESC")
        .arg(DaoHelper::utcTextExpression(QStringLiteral("ct.start_time")),
             DaoHelper::utcTextExpression(QStringLiteral("ct.created_at")));
    const QString order = !byBatch ? batchOrder : QStringLiteral(
        "CASE"
        " WHEN EXISTS (SELECT 1 FROM archive_batch archived"
        " WHERE archived.batch_id=ct.calib_task_id AND archived.archive_path<>'') THEN 0"
        " WHEN ct.status IN ('RUNNING','PENDING') THEN 1"
        " WHEN ct.status='COMPLETED' AND NOT EXISTS (SELECT 1 FROM sub_task child"
        " WHERE child.calib_task_id=ct.calib_task_id"
        " AND (COALESCE(child.result,'') NOT IN ('PASS','FAIL')"
        " OR COALESCE(child.planned_cycle_count,0)<=0"
        " OR COALESCE(child.cycle_count,0)<child.planned_cycle_count)) THEN 2"
        " ELSE 3 END, ") + batchOrder;
    if(byBatch) {
        QString selected=QStringLiteral("SELECT ct.calib_task_id FROM sub_task st JOIN calib_task ct ON ct.calib_task_id=st.calib_task_id LEFT JOIN relay_template rt ON rt.relay_template_id=st.relay_template_id LEFT JOIN test_case tc ON tc.test_case_id=st.test_case_id");
        if(!clause.conds.isEmpty()) selected += " WHERE " + clause.conds.join(" AND ");
        selected += " GROUP BY ct.calib_task_id ORDER BY " + order + " LIMIT ? OFFSET ?";
        sql += " WHERE st.calib_task_id IN (" + selected + ")";
    } else if (!clause.conds.isEmpty())
        sql += QStringLiteral(" WHERE ") + clause.conds.join(QStringLiteral(" AND "));
    sql += QStringLiteral(" ORDER BY ") + order
        + QStringLiteral(", st.slot ASC, st.created_at DESC, st.sub_task_id ASC");
    if(!byBatch) sql += " LIMIT ? OFFSET ?";

    auto q = Database::instance()->prepare(sql);
    for (const QVariant &value : clause.binds)
        q.addBindValue(value);
    q.addBindValue(limit);
    q.addBindValue(offset);
    if (!q.exec()) {
        DaoHelper::logQueryError(QStringLiteral("FIND_SUB_TASK_HISTORY"),
                                 q.lastQuery(), q);
        return {};
    }

    QList<SubTaskHistoryRow> rows;
    while (q.next()) {
        SubTaskHistoryRow row;
        hydrateHistoryRow(q, &row);
        rows.append(row);
    }
    return rows;
}

int SubTaskRepo::countHistory(const QString &relaySn,
                              const QString &taskNo,
                              const QString &reportNo,
                              const QString &modelKeyword,
                              const QString &testCaseKeyword,
                              const QDateTime &from,
                              const QDateTime &to,
                              const QString &result, bool byBatch)
{
    const auto clause = buildHistoryWhere(relaySn, taskNo, reportNo,
                                          modelKeyword, testCaseKeyword,
                                          from, to, result);
    QString sql = QStringLiteral(
        "SELECT COUNT(%1) FROM sub_task AS st"
        " JOIN calib_task AS ct ON ct.calib_task_id=st.calib_task_id"
        " LEFT JOIN relay_template AS rt ON rt.relay_template_id=st.relay_template_id"
        " LEFT JOIN test_case AS tc ON tc.test_case_id=st.test_case_id");
    sql = sql.arg(byBatch ? QStringLiteral("DISTINCT ct.calib_task_id") : QStringLiteral("*"));
    if (!clause.conds.isEmpty())
        sql += QStringLiteral(" WHERE ") + clause.conds.join(QStringLiteral(" AND "));

    auto q = Database::instance()->prepare(sql);
    for (const QVariant &value : clause.binds)
        q.addBindValue(value);
    if (!q.exec()) {
        DaoHelper::logQueryError(QStringLiteral("COUNT_SUB_TASK_HISTORY"),
                                 q.lastQuery(), q);
        return 0;
    }
    return q.next() ? q.value(0).toInt() : 0;
}

bool SubTaskRepo::findHistoryById(const QString &subTaskId,
                                  SubTaskHistoryRow *out, Database *source)
{
    if (subTaskId.isEmpty() || !out)
        return false;
    auto q = (source ? source : Database::instance())->prepare(QStringLiteral(
        "SELECT st.sub_task_id,st.calib_task_id,st.report_no,ct.task_no,ct.relay_model,"
        " st.relay_template_id,"
        " COALESCE(NULLIF(rt.code,''),NULLIF(st.model_code_snap,''),ct.relay_model) AS model_code,"
        " COALESCE(NULLIF(rt.model_name,''),NULLIF(st.model_name_snap,''),ct.relay_model) AS model_name,"
        " st.model_code_snap,st.model_name_snap,st.test_case_id,"
        " COALESCE(NULLIF(tc.name,''),st.test_case_name_snap) AS test_case_name,"
        " COALESCE(NULLIF(tc.version,''),st.test_case_version_snap) AS test_case_version,"
        " st.test_case_name_snap,st.test_case_version_snap,"
        " ct.operator AS operator_name,st.relay_sn,st.slot,st.result,"
        " ct.status AS calib_status,"
        " st.planned_cycle_count,%1 AS cycle_count,st.pass_count,st.fail_count,"
        " st.started_at,st.finished_at"
        " FROM sub_task AS st"
        " JOIN calib_task AS ct ON ct.calib_task_id=st.calib_task_id"
        " LEFT JOIN relay_template AS rt ON rt.relay_template_id=st.relay_template_id"
        " LEFT JOIN test_case AS tc ON tc.test_case_id=st.test_case_id"
        " WHERE st.sub_task_id = ?").arg(source ? QStringLiteral("st.cycle_count")
                                              : QStringLiteral(CONFIRMED_CYCLE_COUNT)));
    q.addBindValue(subTaskId);
    if (!q.exec()) {
        DaoHelper::logQueryError(QStringLiteral("FIND_SUB_TASK_HISTORY_BY_ID"),
                                 q.lastQuery(), q);
        return false;
    }
    if (!q.next())
        return false;
    hydrateHistoryRow(q, out);
    if(!source) {
        auto registered=Database::instance()->prepare("SELECT 1 FROM archive_batch WHERE batch_id=?");
        registered.addBindValue(out->calibTaskId);
        out->archived=registered.exec() && registered.next();
    }
    return true;
}

/**
 * @brief 删除一条 sub_task；外键级联同步清除其测量记录与判定规则快照。
 * @param subTaskId 子任务UUID。
 * @return 成功删除返回 true；记录不存在或SQL失败返回 false。
 */
bool SubTaskRepo::removeById(const QString &subTaskId)
{
    if (subTaskId.isEmpty())
        return false;
    auto query = Database::instance()->prepare(QStringLiteral(
        "DELETE FROM sub_task WHERE sub_task_id=? AND NOT EXISTS"
        " (SELECT 1 FROM archive_batch WHERE batch_id=sub_task.calib_task_id)"));
    query.addBindValue(subTaskId);
    return query.exec() && query.numRowsAffected() == 1;
}

/**
 * @brief 将指定 sub_task 标记为已完成，写入结果、通过/失败计数和不合格项掩码。
 * @param id        目标 sub_task_id(UUID)。
 * @param result    判定结果，如 "PASS" / "FAIL"。
 * @param passCount 通过轮次数。
 * @param failCount 失败轮次数。
 * @param failItems 不合格项目位掩码（与 item_bit 对应）。
 * @return 更新成功返回 true。
 *
 * finished_at 字段由 SQLite 的 CURRENT_TIMESTAMP 自动填充，无需代码传入。
 */
bool SubTaskRepo::markFinished(const QString &id, const QString &result,
                               int passCount, int failCount, int failItems)
{
    if (id.isEmpty()) return false;
    return DaoHelper::execUpdate(Database::instance(), R"(
        UPDATE sub_task SET
            result = ?, cycle_count = ?, pass_count = ?, fail_count = ?, fail_items = ?,
            finished_at = CURRENT_TIMESTAMP
        WHERE sub_task_id = ?
    )", { result, passCount + failCount, passCount, failCount, failItems, id });
}

/** @brief 返回指定槽位所有 sub_task_id，按创建时间升序。 */
QStringList SubTaskRepo::idsBySlot(int slot)
{
    return DaoHelper::queryRows(Database::instance(),
        "SELECT sub_task_id FROM sub_task WHERE slot = ? ORDER BY created_at",
        { slot },
        [](const QSqlQuery &q) { return q.value(0).toString(); });
}

/** @brief 检查指定 calib_task_id 和 slot 下是否存在状态为 PENDING 的子任务。 */
bool SubTaskRepo::hasPending(const QString &calibTaskId, int slot)
{
    auto q = Database::instance()->prepare(R"(
        SELECT 1 FROM sub_task
        WHERE calib_task_id = ? AND slot = ? AND result = 'PENDING' LIMIT 1
    )");
    q.addBindValue(calibTaskId);
    q.addBindValue(slot);
    if (!q.exec()) {
        DaoHelper::logQueryError(QStringLiteral("HAS_PENDING_SUB_TASK"), q.lastQuery(), q);
        return false;
    }
    return q.next();
}

/** @brief 在START_TEST_ACK确认后写入卡槽任务的实际开始时间。 */
bool SubTaskRepo::markStarted(const QString &id)
{
    if (id.isEmpty())
        return false;
    return DaoHelper::execUpdate(
        Database::instance(),
        "UPDATE sub_task SET started_at=COALESCE(started_at,CURRENT_TIMESTAMP)"
        " WHERE sub_task_id=? AND result='PENDING'",
        {id});
}

/**
 * @brief 中止尚未完成的子任务并写入结束时间。
 */
bool SubTaskRepo::markAborted(const QString &id)
{
    if (id.isEmpty())
        return false;
    return DaoHelper::execUpdate(
        Database::instance(),
        "UPDATE sub_task AS st SET result='ABORTED', finished_at=CURRENT_TIMESTAMP,"
        " cycle_count=" CONFIRMED_CYCLE_COUNT
        " WHERE sub_task_id=? AND result='PENDING'",
        {id});
}

#undef CONFIRMED_CYCLE_COUNT
