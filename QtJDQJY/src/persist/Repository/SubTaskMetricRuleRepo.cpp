/**
 * @file SubTaskMetricRuleRepo.cpp
 * @brief 子任务判定规则快照持久化实现。
 */
#include "SubTaskMetricRuleRepo.h"

#include "model/RelayTestProfile.h"
#include "persist/DaoHelper.h"
#include "persist/Database.h"

#include <QSqlQuery>
#include <QVariant>

bool SubTaskMetricRuleRepo::insertRules(
    const QString &subTaskId,
    const QList<RelayMetricRule> &rules)
{
    if (subTaskId.isEmpty() || rules.isEmpty())
        return false;
    for (const RelayMetricRule &rule : rules) {
        QSqlQuery query = Database::instance()->prepare(QStringLiteral(
            "INSERT INTO sub_task_metric_rule "
            "(sub_task_id,template_link_id,item_bit,item_name,channel,unit,"
            " std_min_snap,std_max_snap,required) VALUES (?,?,?,?,?,?,?,?,?)"));
        query.addBindValue(subTaskId);
        query.addBindValue(rule.linkId > 0 ? QVariant(rule.linkId) : QVariant());
        query.addBindValue(rule.itemBit);
        query.addBindValue(rule.name);
        query.addBindValue(rule.channel);
        query.addBindValue(rule.unit);
        query.addBindValue(rule.hasMin ? QVariant(rule.minValue) : QVariant());
        query.addBindValue(rule.hasMax ? QVariant(rule.maxValue) : QVariant());
        query.addBindValue(rule.required ? 1 : 0);
        if (!query.exec()) {
            DaoHelper::logQueryError(QStringLiteral("INSERT_SUB_TASK_RULE"),
                                     query.lastQuery(), query);
            return false;
        }
    }
    return true;
}

QList<SubTaskMetricRuleRow> SubTaskMetricRuleRepo::findBySubTask(
    const QString &subTaskId, Database *source)
{
    return DaoHelper::queryRows(
        (source ? source : Database::instance()),
        "SELECT template_link_id,item_bit,item_name,channel,unit,"
        " std_min_snap,std_max_snap,required FROM sub_task_metric_rule"
        " WHERE sub_task_id=? ORDER BY item_bit,channel",
        QVariantList{subTaskId},
        [](const QSqlQuery &query) {
            SubTaskMetricRuleRow row;
            row.templateLinkId = query.value(0).isNull() ? -1 : query.value(0).toInt();
            row.itemBit = query.value(1).toInt();
            row.itemName = query.value(2).toString();
            row.channel = query.value(3).toString();
            row.unit = query.value(4).toString();
            if (!query.value(5).isNull()) row.minimum = query.value(5).toDouble();
            if (!query.value(6).isNull()) row.maximum = query.value(6).toDouble();
            row.required = query.value(7).toInt() != 0;
            return row;
        });
}
