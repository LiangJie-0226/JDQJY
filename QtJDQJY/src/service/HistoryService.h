/**
 * @file HistoryService.h
 * @brief 历史记录业务服务（分页 + 多条件搜索）。
 */
#ifndef HISTORYSERVICE_H
#define HISTORYSERVICE_H

#include <QObject>
#include <QList>
#include <QString>
#include <QDateTime>

class TestSession;
class Measurement;

/// 搜索条件结构（避免参数列表过长）
struct HistoryQuery {
    QString dutSn;         ///< 被测品 SN（空 = 不过滤）
    QString dutLot;        ///< 批次号（空 = 不过滤）
    QDateTime from;        ///< 开始时间下限（无效 = 不限）
    QDateTime to;          ///< 开始时间上限（无效 = 不限）
    QString result;        ///< "PASS" / "FAIL" / 空 = 全部
    int page = 1;          ///< 页码（1 基）
    int pageSize = 20;     ///< 每页条数
};

/**
 * @class HistoryService
 * @brief 历史记录业务服务（分页 + 多条件搜索）。
 *
 * 面向历史查询页，统一转发 SessionRepo / ResultRepo，
 * UI 不直接访问持久层。
 */
class HistoryService : public QObject
{
    Q_OBJECT
public:
    explicit HistoryService(QObject *parent = nullptr);

    /// 按条件分页查询会话列表（按开始时间降序）
    QList<TestSession *> search(const HistoryQuery &q, QObject *parent = nullptr);

    /// 同条件下的总记录数
    int totalCount(const HistoryQuery &q);

    /// 单个会话的全部测量记录（用于详情/报告）
    QList<Measurement *> resultsOf(int sessionId, QObject *parent = nullptr);

    /// 按 ID 取单个会话（用于详情/导出前校验，UI 不直接访问 SessionRepo）
    TestSession *sessionById(int id, QObject *parent = nullptr);
};

#endif // HISTORYSERVICE_H
