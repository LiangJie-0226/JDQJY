/**
 * @file HistoryService.cpp
 * @brief HistoryService 实现：转发到 SubTaskRepo 历史查询。
 */
#include "HistoryService.h"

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
        q.dutSn, q.dutLot, q.from, q.to, q.result, offset, q.pageSize);

    QList<HistoryRecord> records;
    records.reserve(rows.size());
    for (const auto &row : rows) {
        HistoryRecord record;
        record.subTaskId = row.subTaskId;
        record.calibTaskId = row.calibTaskId;
        record.taskNo = row.taskNo;
        record.relayModel = row.relayModel;
        record.operatorName = row.operatorName;
        record.relaySn = row.relaySn;
        record.slot = row.slot;
        record.result = row.result;
        record.startedAt = row.startedAt;
        record.finishedAt = row.finishedAt;
        records.append(record);
    }
    return records;
}

int HistoryService::totalCount(const HistoryQuery &q) const
{
    return SubTaskRepo::countHistory(q.dutSn, q.dutLot, q.from, q.to, q.result);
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
    out->relayModel = row.relayModel;
    out->operatorName = row.operatorName;
    out->relaySn = row.relaySn;
    out->slot = row.slot;
    out->result = row.result;
    out->startedAt = row.startedAt;
    out->finishedAt = row.finishedAt;
    return true;
}
