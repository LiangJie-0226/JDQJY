/**
 * @file HistoryService.cpp
 * @brief HistoryService 实现：直接转发到 SessionRepo / ResultRepo。
 */
#include "HistoryService.h"
#include "persist/Repository/SessionRepo.h"
#include "persist/Repository/ResultRepo.h"

HistoryService::HistoryService(QObject *parent) : QObject(parent) {}

QList<TestSession *> HistoryService::search(const HistoryQuery &q, QObject *parent)
{
    int p = q.page < 1 ? 1 : q.page;
    int offset = (p - 1) * q.pageSize;
    return SessionRepo::search(q.dutSn, q.dutLot, q.from, q.to, q.result,
                               offset, q.pageSize, parent);
}

int HistoryService::totalCount(const HistoryQuery &q)
{
    return SessionRepo::countSearch(q.dutSn, q.dutLot, q.from, q.to, q.result);
}

QList<Measurement *> HistoryService::resultsOf(int sessionId, QObject *parent)
{
    return ResultRepo::queryBySession(sessionId, parent);
}

TestSession *HistoryService::sessionById(int id, QObject *parent)
{
    return SessionRepo::getById(id, parent);
}
