/**
* @file TemplateRepo.cpp
 * @brief relay_template 主表 CRUD 与执行阈值装载实现。
*
* Author : LiangJie
* Created: 2026-08-08
*/
#include "TemplateRepo.h"
#include "persist/Database.h"
#include "persist/DaoHelper.h"
#include "model/RelayTemplate.h"

#include <QSqlQuery>
#include <QSqlRecord>
#include <QVariant>
#include <QDateTime>

// ========== 静态行映射辅助函数 ==========

namespace {

/**
 * @brief 将显式列查询的当前行转换为 RelayTemplate 对象。
 *
 * 注：RelayTemplate::coilVoltage 为兼容旧字段的 QString，因此 SQL 读出后用
 *      q.value(...).toString() 而非 toDouble()。
 */
RelayTemplate *templateFromQuery(const QSqlQuery &q, QObject *parent)
{
    auto *t = new RelayTemplate(parent);
    t->setId(q.value("relay_template_id").toInt());
    t->setCode(q.value("code").toString());
    t->setModelName(q.value("model_name").toString());
    t->setVoltageType(q.value("voltage_type").toString());
    t->setCoilVoltage(q.value("coil_voltage").toString());
    t->setContactGroups(q.value("contact_groups").toInt());
    t->setManufacturer(q.value("manufacturer").toString());
    t->setRatedVoltage(q.value("rated_voltage").toDouble());
    t->setRatedCurrent(q.value("rated_current").toDouble());
    t->setRecordStatus(q.value("status").toInt() != 0
                           ? RecordStatus::Active
                           : RecordStatus::Inactive);
    t->setNotes(q.value("notes").toString());
    t->setCreatedAt(q.value("created_at").toDateTime());
    t->setUpdatedAt(q.value("updated_at").toDateTime());
    return t;
}

// bool01 / likeOf 见 persist/DaoHelper.h
using DaoHelper::bool01;
using DaoHelper::likeOf;

} // namespace

// ========== RelayTemplate 主表 CRUD ==========

bool TemplateRepo::insert(RelayTemplate *t)
{
    if (!t) return false;
    const QDateTime now = QDateTime::currentDateTime();
    QVariantList binds {
        t->code(), t->modelName(), t->voltageType(), t->coilVoltage(),
        t->contactGroups(), t->manufacturer(), t->ratedVoltage(),
        t->ratedCurrent(), bool01(t->recordStatus() == RecordStatus::Active),
        t->notes(), now, now
    };
    int newId = DaoHelper::execInsert(Database::instance(),
        "INSERT INTO relay_template"
        " (code, model_name, voltage_type, coil_voltage, contact_groups, manufacturer,"
        "  rated_voltage, rated_current, status, notes, created_at, updated_at)"
        " VALUES (?,?,?,?,?,?,?,?,?,?,?,?)", binds);
    if (newId < 0) return false;
    t->setId(newId);
    t->setCreatedAt(now);
    t->setUpdatedAt(now);
    return true;
}

bool TemplateRepo::update(RelayTemplate *t)
{
    if (!t || t->id() < 0) return false;
    const QDateTime now = QDateTime::currentDateTime();
    QVariantList binds {
        t->code(), t->modelName(), t->voltageType(), t->coilVoltage(),
        t->contactGroups(), t->manufacturer(), t->ratedVoltage(),
        t->ratedCurrent(), bool01(t->recordStatus() == RecordStatus::Active),
        t->notes(), now, t->id()
    };
    bool ok = DaoHelper::execUpdate(Database::instance(),
        "UPDATE relay_template SET"
        " code=?, model_name=?, voltage_type=?, coil_voltage=?, contact_groups=?,"
        " manufacturer=?, rated_voltage=?, rated_current=?, status=?, notes=?, updated_at=?"
        " WHERE relay_template_id=?", binds);
    if (ok) t->setUpdatedAt(now);
    return ok;
}

bool TemplateRepo::remove(int id)
{
    return DaoHelper::execUpdate(Database::instance(),
        "DELETE FROM relay_template WHERE relay_template_id=?",
        QVariantList{id});
}

/**
 * @brief 按 id 查询模板并 hydrate 默认阈值（创建时间、附带的 items/configs）。
 */
RelayTemplate *TemplateRepo::findById(int id, QObject *parent)
{
    auto *t = DaoHelper::queryOne(Database::instance(),
        "SELECT relay_template_id, code, model_name, voltage_type, coil_voltage,"
        " contact_groups, manufacturer, rated_voltage, rated_current, status, notes,"
        " created_at, updated_at FROM relay_template WHERE relay_template_id=?",
        QVariantList{id},
        [parent](const QSqlQuery &q) -> RelayTemplate * {
            return templateFromQuery(q, parent);
        });
    if (!t) return nullptr;
    hydrateThresholds(t);
    return t;
}

/**
 * @brief 取全部启用的型号（下拉框 / 选择器用，上限由 SQL hardcode 1000）。
 */
QList<RelayTemplate *> TemplateRepo::findAllEnabled(QObject *parent)
{
    QList<RelayTemplate *> templates = DaoHelper::queryRows(Database::instance(),
        "SELECT relay_template_id, code, model_name, voltage_type, coil_voltage,"
        " contact_groups, manufacturer, rated_voltage, rated_current, status, notes,"
        " created_at, updated_at FROM relay_template WHERE status=1"
        " ORDER BY code LIMIT 1000",
        {},
        [parent](const QSqlQuery &q) -> RelayTemplate * {
            return templateFromQuery(q, parent);
        });
    for (RelayTemplate *relayTemplate : templates)
        hydrateThresholds(relayTemplate);
    return templates;
}

/**
 * @brief 关键字模糊匹配（用于 search/历史选模板）。
 */
QList<RelayTemplate *> TemplateRepo::findPage(const QString &keyword,
                                              int offset, int limit,
                                              QObject *parent)
{
    QList<RelayTemplate *> out;
    auto q = Database::instance()->prepare(R"(
        SELECT relay_template_id, code, model_name, voltage_type, coil_voltage,
               contact_groups, manufacturer, rated_voltage, rated_current, status,
               notes, created_at, updated_at
        FROM relay_template
        WHERE code LIKE ? OR model_name LIKE ? OR manufacturer LIKE ?
        ORDER BY updated_at DESC
        LIMIT ? OFFSET ?
    )");
    const QString kw = likeOf(keyword);
    q.addBindValue(kw);
    q.addBindValue(kw);
    q.addBindValue(kw);
    q.addBindValue(limit);
    q.addBindValue(offset);
    if (!q.exec()) {
        DaoHelper::logQueryError(QStringLiteral("FIND_TEMPLATE_PAGE"), q.lastQuery(), q);
        return out;
    }
    while (q.next()) {
        RelayTemplate *relayTemplate = templateFromQuery(q, parent);
        hydrateThresholds(relayTemplate);
        out << relayTemplate;
    }
    return out;
}

/**
 * @brief 带电压类型/触点组过滤的型号分页列表。
 */
QList<RelayTemplate *> TemplateRepo::findPageFiltered(
    const QString &keyword,
    const QString &voltageType,
    int contactGroups,
    int offset,
    int limit,
    QObject *parent)
{
    QList<RelayTemplate *> out;
    QString sql = QStringLiteral(
        "SELECT relay_template_id, code, model_name, voltage_type, coil_voltage,"
        " contact_groups, manufacturer, rated_voltage, rated_current, status, notes,"
        " created_at, updated_at FROM relay_template");
    QStringList conds;
    QVariantList binds;
    if (!keyword.isEmpty()) {
        const QString kw = likeOf(keyword);
        conds << "(code LIKE ? OR model_name LIKE ? OR manufacturer LIKE ?)";
        binds << kw << kw << kw;
    }
    if (!voltageType.isEmpty()) {
        conds << "voltage_type = ?";
        binds << voltageType;
    }
    if (contactGroups > 0) {
        conds << "contact_groups = ?";
        binds << contactGroups;
    }
    if (!conds.isEmpty())
        sql += " WHERE " + conds.join(" AND ");
    sql += " ORDER BY updated_at DESC LIMIT ? OFFSET ?";
    binds << limit << offset;

    auto q = Database::instance()->prepare(sql);
    for (const auto &v : binds) q.addBindValue(v);
    if (!q.exec()) {
        DaoHelper::logQueryError(QStringLiteral("FILTER_TEMPLATE_PAGE"), sql, q);
        return out;
    }
    while (q.next()) {
        RelayTemplate *relayTemplate = templateFromQuery(q, parent);
        hydrateThresholds(relayTemplate);
        out << relayTemplate;
    }
    return out;
}

/** @brief 关键字模式下的型号总数（用于分页栏）。 */
int TemplateRepo::count(const QString &keyword)
{
    auto q = Database::instance()->prepare(R"(
        SELECT COUNT(*) FROM relay_template
        WHERE code LIKE ? OR model_name LIKE ? OR manufacturer LIKE ?
    )");
    const QString kw = likeOf(keyword);
    q.addBindValue(kw);
    q.addBindValue(kw);
    q.addBindValue(kw);
    if (!q.exec()) {
        DaoHelper::logQueryError(QStringLiteral("COUNT_TEMPLATE"), q.lastQuery(), q);
        return 0;
    }
    if (!q.next())
        return 0;
    return q.value(0).toInt();
}

/** @brief 带过滤的型号总数。 */
int TemplateRepo::countFiltered(const QString &keyword,
                                 const QString &voltageType,
                                 int contactGroups)
{
    QString sql = "SELECT COUNT(*) FROM relay_template";
    QStringList conds;
    QVariantList binds;
    if (!keyword.isEmpty()) {
        const QString kw = likeOf(keyword);
        conds << "(code LIKE ? OR model_name LIKE ? OR manufacturer LIKE ?)";
        binds << kw << kw << kw;
    }
    if (!voltageType.isEmpty()) {
        conds << "voltage_type = ?";
        binds << voltageType;
    }
    if (contactGroups > 0) {
        conds << "contact_groups = ?";
        binds << contactGroups;
    }
    if (!conds.isEmpty())
        sql += " WHERE " + conds.join(" AND ");

    auto q = Database::instance()->prepare(sql);
    for (const auto &v : binds) q.addBindValue(v);
    if (!q.exec()) {
        DaoHelper::logQueryError(QStringLiteral("COUNT_FILTERED_TEMPLATE"), sql, q);
        return 0;
    }
    if (!q.next())
        return 0;
    return q.value(0).toInt();
}

/**
 * @brief 从 template_item_link 查询阈值数据并填充到 RelayTemplate 的计算属性。
 *
 * 该函数是“型号基础信息”与“型号指标配置”的唯一组装入口。
 */
void TemplateRepo::hydrateThresholds(RelayTemplate *t)
{
    if (!t || t->id() < 0) return;
    auto q = Database::instance()->prepare(R"(
        SELECT i.item_bit, l.channel, l.std_min, l.std_max, l.enabled, l.required
        FROM template_item_link l
        JOIN template_item i ON l.template_item_id = i.template_item_id
        WHERE l.relay_template_id = ?
    )");
    q.addBindValue(t->id());
    if (!q.exec()) {
        DaoHelper::logQueryError(QStringLiteral("HYDRATE_TEMPLATE"),
                                 q.lastQuery(), q);
        return;
    }

    int enabledMask = 0;
    int requiredMask = 0;
    while (q.next()) {
        const int itemBit = q.value("item_bit").toInt();
        const QString channel = q.value("channel").toString();
        const QVariant minimum = q.value("std_min");
        const QVariant maximum = q.value("std_max");
        if (q.value("enabled").toInt() != 0)
            enabledMask |= (1 << itemBit);
        if (q.value("required").toInt() != 0)
            requiredMask |= (1 << itemBit);

        switch (itemBit) {
        case 0:
            if (!maximum.isNull()) t->setPowerMax(maximum.toDouble());
            break;
        case 1:
            if (!minimum.isNull()) t->setCoilRMin(minimum.toDouble());
            if (!maximum.isNull()) t->setCoilRMax(maximum.toDouble());
            break;
        case 2:
            if (!maximum.isNull()) t->setPickupVMax(maximum.toDouble());
            break;
        case 3:
            if (!maximum.isNull()) t->setHoldVoltage(maximum.toDouble());
            break;
        case 4:
            if (!minimum.isNull()) t->setReturnVMin(minimum.toDouble());
            break;
        case 5:
            if (!maximum.isNull() && channel == QStringLiteral("NC"))
                t->setContactRMaxNc(maximum.toDouble());
            if (!maximum.isNull() && channel == QStringLiteral("NO"))
                t->setContactRMaxNo(maximum.toDouble());
            break;
        case 6:
            if (!maximum.isNull()) t->setPickupTimeMaxMs(maximum.toDouble());
            break;
        case 7:
            if (!maximum.isNull()) t->setReturnTimeMaxMs(maximum.toDouble());
            break;
        default:
            break;
        }
    }
    t->setEnabledItems(enabledMask);
    t->setRequiredItems(requiredMask);
}
