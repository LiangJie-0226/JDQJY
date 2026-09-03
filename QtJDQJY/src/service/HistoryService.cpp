/**
 * @file HistoryService.cpp
 * @brief HistoryService 实现：转发到 SubTaskRepo 历史查询。
 */
#include "HistoryService.h"

#include "persist/Repository/CalibTaskRepo.h"
#include "persist/Repository/SubTaskRepo.h"

HistoryService::HistoryService(QObject *parent)
    : QObject(parent)
{
}

QList<HistoryRecord> HistoryService::search(const HistoryQuery &q) const
{
    const int page = q.page < 1 ? 1 : q.page;
    const int offset = (page - 1) * q.pageSize;
    const auto rows = SubTaskRepo::findHistoryPage(
        q.dutSn, q.dutLot, q.reportNo, q.modelKeyword, q.testCaseKeyword,
        q.from, q.to, q.result, offset, q.pageSize);

    QList<HistoryRecord> records;
    records.reserve(rows.size());
    for (const auto &row : rows) {
        HistoryRecord record;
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

int HistoryService::totalCount(const HistoryQuery &q) const
{
    return SubTaskRepo::countHistory(
        q.dutSn, q.dutLot, q.reportNo, q.modelKeyword, q.testCaseKeyword,
        q.from, q.to, q.result);
}

bool HistoryService::recordById(const QString &subTaskId,
                                HistoryRecord *out) const
{
    if (!out || subTaskId.isEmpty())
        return false;
    SubTaskHistoryRow row;
    if (!SubTaskRepo::findHistoryById(subTaskId, &row))
        return false;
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
    out->plannedCycleCount = row.plannedCycleCount;
    out->completedCycleCount = row.completedCycleCount;
    out->passCount = row.passCount;
    out->failCount = row.failCount;
    out->startedAt = row.startedAt;
    out->finishedAt = row.finishedAt;
    return true;
}

bool HistoryService::deleteRecord(const QString &subTaskId, QString *errorText)
{
    if (subTaskId.isEmpty()) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("记录编号为空");
        return false;
    }
    HistoryRecord record;
    if (!recordById(subTaskId, &record)) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("历史记录不存在或已被删除");
        return false;
    }
    if (!SubTaskRepo::removeById(subTaskId)) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("删除试验记录失败");
        return false;
    }
    /* 批次再无其他子任务时清掉空批次，避免历史页遗留孤儿任务。 */
    (void)CalibTaskRepo::deleteIfEmpty(record.calibTaskId);
    return true;
}
