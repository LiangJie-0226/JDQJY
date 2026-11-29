/**
 * @file HistoryService.cpp
 * @brief HistoryService 实现：转发到 SubTaskRepo 历史查询。
 */
#include "HistoryService.h"
#include "ArchiveService.h"

#include "persist/Database.h"
#include "persist/TransactionGuard.h"
#include <QSqlQuery>
#include "persist/Repository/SubTaskRepo.h"

HistoryService::HistoryService(QObject *parent)
    : QObject(parent)
{
}

QList<HistoryRecord> HistoryService::search(const HistoryQuery &q, bool byBatch) const
{
    const int page = q.page < 1 ? 1 : q.page;
    const int offset = (page - 1) * q.pageSize;
    const auto rows = SubTaskRepo::findHistoryPage(
        q.dutSn, q.dutLot, q.reportNo, q.modelKeyword, q.testCaseKeyword,
        q.from, q.to, q.result, offset, q.pageSize, byBatch);

    QList<HistoryRecord> records;
    records.reserve(rows.size());
    for (const auto &row : rows) {
        HistoryRecord record;
        record.archived = row.archived;
        record.subTaskId = row.subTaskId;
        record.calibTaskId = row.calibTaskId;
        record.taskNo = row.taskNo;
        record.reportNo = row.reportNo;
        record.relayModel = row.relayModel;
        record.relayTemplateId = row.relayTemplateId;
        record.modelCode = row.modelCode;
        record.modelName = row.modelName;
        record.modelCodeSnapshot = row.modelCodeSnapshot;
        record.modelNameSnapshot = row.modelNameSnapshot;
        record.testCaseId = row.testCaseId;
        record.testCaseName = row.testCaseName;
        record.testCaseVersion = row.testCaseVersion;
        record.testCaseNameSnapshot = row.testCaseNameSnapshot;
        record.testCaseVersionSnapshot = row.testCaseVersionSnapshot;
        record.operatorName = row.operatorName;
        record.relaySn = row.relaySn;
        record.slot = row.slot;
        record.result = row.result;
        record.calibStatus = row.calibStatus;
        record.plannedCycleCount = row.plannedCycleCount;
        record.completedCycleCount = row.completedCycleCount;
        record.passCount = row.passCount;
        record.failCount = row.failCount;
        record.startedAt = row.startedAt;
        record.finishedAt = row.finishedAt;
        records.append(record);
    }
    return records;
}

int HistoryService::totalCount(const HistoryQuery &q, bool byBatch) const
{
    return SubTaskRepo::countHistory(
        q.dutSn, q.dutLot, q.reportNo, q.modelKeyword, q.testCaseKeyword,
        q.from, q.to, q.result, byBatch);
}

bool HistoryService::recordById(const QString &subTaskId,
                                HistoryRecord *out) const
{
    if (!out || subTaskId.isEmpty())
        return false;
    SubTaskHistoryRow row;
    if (!SubTaskRepo::findHistoryById(subTaskId, &row))
        return false;
    out->archived = row.archived;
    out->subTaskId = row.subTaskId;
    out->calibTaskId = row.calibTaskId;
    out->taskNo = row.taskNo;
    out->reportNo = row.reportNo;
    out->relayModel = row.relayModel;
    out->relayTemplateId = row.relayTemplateId;
    out->modelCode = row.modelCode;
    out->modelName = row.modelName;
    out->modelCodeSnapshot = row.modelCodeSnapshot;
    out->modelNameSnapshot = row.modelNameSnapshot;
    out->testCaseId = row.testCaseId;
    out->testCaseName = row.testCaseName;
    out->testCaseVersion = row.testCaseVersion;
    out->testCaseNameSnapshot = row.testCaseNameSnapshot;
    out->testCaseVersionSnapshot = row.testCaseVersionSnapshot;
    out->operatorName = row.operatorName;
    out->relaySn = row.relaySn;
    out->slot = row.slot;
    out->result = row.result;
    out->calibStatus = row.calibStatus;
    out->plannedCycleCount = row.plannedCycleCount;
    out->completedCycleCount = row.completedCycleCount;
    out->passCount = row.passCount;
    out->failCount = row.failCount;
    out->startedAt = row.startedAt;
    out->finishedAt = row.finishedAt;
    return true;
}

bool HistoryService::deleteBatch(const QString &batchId, QString *errorText,
                                 QStringList *deletedReports)
{
    const auto fail = [errorText](const QString &message) {
        if (errorText)
            *errorText = message;
        return false;
    };
    auto *db = Database::instance();
    TransactionGuard transaction(db);
    if (!transaction)
        return fail(tr("无法开始删除事务"));

    auto status = db->prepare(
        "SELECT status, EXISTS(SELECT 1 FROM archive_batch WHERE batch_id=ct.calib_task_id),"
        " EXISTS(SELECT 1 FROM sub_task WHERE calib_task_id=ct.calib_task_id AND result='PENDING')"
        " FROM calib_task ct WHERE calib_task_id=?");
    status.addBindValue(batchId);
    if (!status.exec() || !status.next())
        return fail(tr("主任务不存在或无法读取"));
    const bool archived = status.value(1).toBool();
    const QString state = status.value(0).toString();
    if (status.value(2).toBool() || (state != QStringLiteral("COMPLETED") && state != QStringLiteral("ABORTED")))
        return fail(tr("试验仍在运行或等待确认，无法删除"));
    status.finish();

    QStringList ids;
    auto reports = db->prepare("SELECT sub_task_id FROM sub_task WHERE calib_task_id=?");
    reports.addBindValue(batchId);
    if (!reports.exec())
        return fail(tr("无法读取关联工位报告"));
    while (reports.next())
        ids.append(reports.value(0).toString());
    if (reports.lastError().isValid())
        return fail(tr("无法读取关联工位报告"));
    reports.finish();

    if (archived) {
        auto catalog = db->prepare("DELETE FROM archive_batch WHERE batch_id=?");
        catalog.addBindValue(batchId);
        if (!catalog.exec() || catalog.numRowsAffected() != 1)
            return fail(tr("删除归档登记失败"));
    }

    // 主库启用了外键级联，测量记录、规则和恢复快照随工位报告一起删除。
    auto remove = db->prepare("DELETE FROM calib_task WHERE calib_task_id=?");
    remove.addBindValue(batchId);
    if (!remove.exec() || remove.numRowsAffected() != 1 || !transaction.commit())
        return fail(tr("删除主任务失败，关联数据已保留"));
    if (deletedReports)
        *deletedReports = ids;
    if (errorText)
        errorText->clear();
    return true;
}

bool HistoryService::deleteRecord(const QString &subTaskId, QString *errorText)
{
    HistoryRecord record;
    if (!recordById(subTaskId, &record)) {
        if (errorText)
            *errorText = tr("历史记录不存在或已被删除");
        return false;
    }
    if (!ArchiveService::registeredPath(record.calibTaskId).isEmpty()) {
        if (errorText) *errorText = tr("归档报告为只读，请从主任务删除");
        return false;
    }
    return deleteBatch(record.calibTaskId, errorText);
}
