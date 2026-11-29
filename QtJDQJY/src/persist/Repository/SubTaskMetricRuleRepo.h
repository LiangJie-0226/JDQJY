/**
 * @file SubTaskMetricRuleRepo.h
 * @brief 子任务判定规则快照数据访问对象。
 */
#ifndef SUBTASKMETRICRULEREPO_H
#define SUBTASKMETRICRULEREPO_H

#include <QList>
#include <QString>
class Database;
#include <optional>

struct RelayMetricRule;

/** @brief 报告展示使用的执行时指标规则。 */
struct SubTaskMetricRuleRow
{
    int templateLinkId = -1;
    int itemBit = -1;
    QString itemName;
    QString channel;
    QString unit;
    std::optional<double> minimum;
    std::optional<double> maximum;
    bool required = false;
};

/** @brief 读写 sub_task_metric_rule 表。 */
class SubTaskMetricRuleRepo final
{
public:
    /** @brief 在调用方事务中写入一个子任务的完整规则快照。 */
    static bool insertRules(const QString &subTaskId,
                            const QList<RelayMetricRule> &rules);
    /** @brief 查询一个子任务的执行时规则。 */
    static QList<SubTaskMetricRuleRow> findBySubTask(const QString &subTaskId, Database *source = nullptr);
};

#endif // SUBTASKMETRICRULEREPO_H
