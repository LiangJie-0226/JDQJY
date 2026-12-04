/**
 * @file TemplateCaseLinkRepo.cpp
 * @brief 继电器型号、测试案例与指标选择关联持久化实现。
 */
#include "TemplateCaseLinkRepo.h"

#include "persist/DaoHelper.h"
#include "persist/Database.h"
#include "persist/TransactionGuard.h"

#include <QSet>
#include <QDebug>
#include <QSqlQuery>
#include <QVariant>

QList<int> TemplateCaseLinkRepo::findCaseIds(int templateId)
{
    return DaoHelper::queryRows(
        Database::instance(),
        "SELECT test_case_id FROM template_case_link"
        " WHERE relay_template_id=? ORDER BY test_case_id",
        QVariantList{templateId},
        [](const QSqlQuery &query) { return query.value(0).toInt(); });
}

QStringList TemplateCaseLinkRepo::findTemplateCodesForCase(int caseId)
{
    return DaoHelper::queryRows(
        Database::instance(),
        "SELECT rt.code FROM template_case_link AS l"
        " JOIN relay_template AS rt ON rt.relay_template_id=l.relay_template_id"
        " WHERE l.test_case_id=? ORDER BY rt.code",
        QVariantList{caseId},
        [](const QSqlQuery &query) { return query.value(0).toString(); });
}

bool TemplateCaseLinkRepo::replaceCaseIds(
    int templateId, const QList<int> &caseIds,
        bool useOwnTransaction)
{
    if (templateId <= 0)
        return false;

    TransactionGuard transaction(useOwnTransaction ? Database::instance() : nullptr);
    if (useOwnTransaction && !transaction)
        return false;
    if (!DaoHelper::execUpdate(
            Database::instance(),
            "DELETE FROM template_case_link WHERE relay_template_id=?",
            QVariantList{templateId})) {
        transaction.rollback();
        return false;
    }

    QSet<int> uniqueCaseIds;
    for (int caseId : caseIds) {
        if (caseId <= 0 || uniqueCaseIds.contains(caseId))
            continue;
        uniqueCaseIds.insert(caseId);
        if (DaoHelper::execInsert(
                Database::instance(),
                "INSERT INTO template_case_link (relay_template_id, test_case_id)"
                " VALUES (?,?)",
                QVariantList{templateId, caseId}) < 0) {
            transaction.rollback();
            return false;
        }
    }
    return !useOwnTransaction || transaction.commit();
}

QList<TemplateCaseMetricSelection> TemplateCaseLinkRepo::findMetricSelections(
    int templateId, int caseId)
{
    return DaoHelper::queryRows(
        Database::instance(),
        "SELECT i.item_bit, i.item_name, l.channel"
        " FROM template_case_item_link AS l"
        " JOIN template_item AS i ON i.template_item_id=l.template_item_id"
        " WHERE l.relay_template_id=? AND l.test_case_id=?"
        " ORDER BY i.item_bit, l.channel",
        QVariantList{templateId, caseId},
        [](const QSqlQuery &query) {
            TemplateCaseMetricSelection selection;
            selection.itemBit = query.value(0).toInt();
            selection.name = query.value(1).toString();
            selection.channel = query.value(2).toString();
            return selection;
        });
}

bool TemplateCaseLinkRepo::replaceMetricSelections(
    int templateId,
    int caseId,
    const QList<TemplateCaseMetricSelection> &selections,
        bool useOwnTransaction)
{
    if (templateId <= 0 || caseId <= 0)
        return false;

    TransactionGuard transaction(useOwnTransaction ? Database::instance() : nullptr);
    if (useOwnTransaction && !transaction)
        return false;
    if (!DaoHelper::execUpdate(
            Database::instance(),
            "DELETE FROM template_case_item_link"
            " WHERE relay_template_id=? AND test_case_id=?",
            QVariantList{templateId, caseId})) {
        transaction.rollback();
        return false;
    }

    QSet<QString> uniqueSelections;
    for (const TemplateCaseMetricSelection &selection : selections) {
        if (selection.itemBit < 0 || selection.itemBit > 11) {
            transaction.rollback();
            return false;
        }
        const QString uniqueKey = QStringLiteral("%1:%2")
                                      .arg(selection.itemBit)
                                      .arg(selection.channel);
        if (uniqueSelections.contains(uniqueKey))
            continue;
        uniqueSelections.insert(uniqueKey);

        QSqlQuery query = Database::instance()->prepare(
            "INSERT INTO template_case_item_link"
            " (relay_template_id, test_case_id, template_item_id, channel)"
            " SELECT ?, ?, template_item_id, ?"
            " FROM template_item WHERE item_bit=?");
        query.addBindValue(templateId);
        query.addBindValue(caseId);
        // 与型号指标表使用相同的无通道表示，确保关联可以按通道匹配。
        query.addBindValue(selection.channel.isNull() ? QStringLiteral("") : selection.channel);
        query.addBindValue(selection.itemBit);
        if (!query.exec()) {
            DaoHelper::logQueryError(QStringLiteral("REPLACE_CASE_METRIC"),
                                     query.lastQuery(), query);
            transaction.rollback();
            return false;
        }
        if (query.numRowsAffected() != 1) {
            qWarning().noquote()
                << QStringLiteral("[Persist][REPLACE_CASE_METRIC] "
                                  "指标位 bit%1 在 template_item 中不存在")
                       .arg(selection.itemBit);
            transaction.rollback();
            return false;
        }
    }
    return !useOwnTransaction || transaction.commit();
}
