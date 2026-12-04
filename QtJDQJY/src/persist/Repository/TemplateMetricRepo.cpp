/**
 * @file TemplateMetricRepo.cpp
 * @brief 测试指标字典及型号指标配置持久化实现。
 */
#include "TemplateMetricRepo.h"

#include "model/TemplateItem.h"
#include "model/TemplateItemConfig.h"
#include "persist/DaoHelper.h"
#include "persist/Database.h"
#include "persist/TransactionGuard.h"

#include <QSqlQuery>
#include <QVariant>

QList<TemplateItem *> TemplateMetricRepo::findAllDefinitions(QObject *parent, Database *source)
{
    return DaoHelper::queryRows(
        (source ? source : Database::instance()),
        "SELECT template_item_id, item_bit, item_name, unit, std_min, std_max,"
        " description, status FROM template_item ORDER BY item_bit ASC",
        {},
        [parent](const QSqlQuery &query) -> TemplateItem * {
            auto *item = new TemplateItem(parent);
            item->setId(query.value("template_item_id").toInt());
            item->setItemBit(query.value("item_bit").toInt());
            item->setItemName(query.value("item_name").toString());
            item->setUnit(query.value("unit").toString());
            if (query.value("std_min").isNull())
                item->clearStdMin();
            else
                item->setStdMin(query.value("std_min").toDouble());
            if (query.value("std_max").isNull())
                item->clearStdMax();
            else
                item->setStdMax(query.value("std_max").toDouble());
            item->setDescription(query.value("description").toString());
            item->setStatus(query.value("status").toInt() != 0);
            return item;
        });
}

QList<TemplateItemConfig *> TemplateMetricRepo::findByTemplate(
    int templateId, QObject *parent, Database *source)
{
    return DaoHelper::queryRows(
        (source ? source : Database::instance()),
        "SELECT l.link_id, l.relay_template_id, l.template_item_id,"
        " l.channel, l.std_min, l.std_max, l.enabled, l.required,"
        " i.item_bit, i.item_name, i.unit, i.description"
        " FROM template_item_link AS l"
        " JOIN template_item AS i ON i.template_item_id=l.template_item_id"
        " WHERE l.relay_template_id=?"
        " ORDER BY i.item_bit ASC, l.channel ASC",
        QVariantList{templateId},
        [parent](const QSqlQuery &query) -> TemplateItemConfig * {
            auto *config = new TemplateItemConfig(parent);
            config->setLinkId(query.value("link_id").toInt());
            config->setRelayTemplateId(query.value("relay_template_id").toInt());
            config->setDefId(query.value("template_item_id").toInt());
            config->setItemBit(query.value("item_bit").toInt());
            config->setItemName(query.value("item_name").toString());
            config->setChannel(query.value("channel").toString());
            config->setUnit(query.value("unit").toString());
            config->setDescription(query.value("description").toString());
            if (query.value("std_min").isNull())
                config->clearStdMin();
            else
                config->setStdMin(query.value("std_min").toDouble());
            if (query.value("std_max").isNull())
                config->clearStdMax();
            else
                config->setStdMax(query.value("std_max").toDouble());
            config->setEnabled(query.value("enabled").toInt() != 0);
            config->setRequired(query.value("required").toInt() != 0);
            return config;
        });
}

bool TemplateMetricRepo::replaceByTemplate(
    int templateId, const QList<TemplateItemConfig *> &configs,
        bool useOwnTransaction)
{
    if (templateId <= 0)
        return false;

    TransactionGuard transaction(useOwnTransaction ? Database::instance() : nullptr);
    if (useOwnTransaction && !transaction)
        return false;
    if (!DaoHelper::execUpdate(
            Database::instance(),
            "DELETE FROM template_item_link WHERE relay_template_id=?",
            QVariantList{templateId})) {
        transaction.rollback();
        return false;
    }

    for (const TemplateItemConfig *config : configs) {
        if (!config || config->defId() <= 0) {
            transaction.rollback();
            return false;
        }
        const QVariantList bindings {
            templateId,
            config->defId(),
            // 普通指标没有通道，数据库用空字符串而不是 SQL NULL 保存。
            config->channel().isNull() ? QStringLiteral("") : config->channel(),
            config->hasMin() ? QVariant(config->stdMin()) : QVariant(),
            config->hasMax() ? QVariant(config->stdMax()) : QVariant(),
            DaoHelper::bool01(config->enabled()),
            DaoHelper::bool01(config->required())
        };
        if (DaoHelper::execInsert(
                Database::instance(),
                "INSERT INTO template_item_link"
                " (relay_template_id, template_item_id, channel, std_min, std_max,"
                " enabled, required) VALUES (?,?,?,?,?,?,?)",
                bindings) < 0) {
            transaction.rollback();
            return false;
        }
    }
    return !useOwnTransaction || transaction.commit();
}
