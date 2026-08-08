/**
 * @file TemplateRepo.cpp
 * @brief TemplateRepo 实现：CRUD + 分页/过滤查询 + 指标定义/配置 + 案例关联读写。
 *
 * Author : LiangJie
 * Created: 2026-04-26
 * Updated: 2026-05-07
 *   - template_item 改为基础定义表
 *   - 新增 template_item_link 中间表与 TemplateItemConfig 模型
 *   - hydrateThresholds 改为从中间表查询
 */
#include "TemplateRepo.h"
#include "persist/Database.h"
#include "model/RelayTemplate.h"
#include "model/TemplateItem.h"
#include "model/TemplateItemConfig.h"

#include <QSqlQuery>
#include <QSqlRecord>
#include <QVariant>
#include <QDateTime>

// ───── 私有辅助：行 → RelayTemplate ────────────────────────────────────────
static RelayTemplate *fromRow(QSqlQuery &q, QObject *parent)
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
    // 测试指标阈值统一由 template_item_link 中间表管理
    const QVariant rawStatus = q.value("status");
    const QString  statusStr = rawStatus.toString().trimmed();
    bool isActive = false;
    if (statusStr.compare("ACTIVE", Qt::CaseInsensitive) == 0)       isActive = true;
    else if (statusStr.compare("INACTIVE", Qt::CaseInsensitive) == 0) isActive = false;
    else                                                              isActive = (rawStatus.toInt() == 1);
    t->setStatus(isActive ? "ACTIVE" : "INACTIVE");
    t->setNotes(q.value("notes").toString());
    t->setCreatedAt(q.value("created_at").toDateTime());
    t->setUpdatedAt(q.value("updated_at").toDateTime());
    return t;
}

// ───── relay_template CRUD ────────────────────────────────────────────────
bool TemplateRepo::insert(RelayTemplate *t)
{
    if (!t) return false;
    QDateTime now = QDateTime::currentDateTime();
    auto q = Database::instance()->prepare(R"(
        INSERT INTO relay_template
        (code, model_name, voltage_type, coil_voltage, contact_groups, manufacturer,
         rated_voltage, rated_current, status, notes, created_at, updated_at)
        VALUES (?,?,?,?,?,?,?,?,?,?,?,?)
    )");
    q.addBindValue(t->code());
    q.addBindValue(t->modelName());
    q.addBindValue(t->voltageType());
    q.addBindValue(t->coilVoltage());
    q.addBindValue(t->contactGroups());
    q.addBindValue(t->manufacturer());
    q.addBindValue(t->ratedVoltage());
    q.addBindValue(t->ratedCurrent());
    q.addBindValue(t->status() == "ACTIVE" ? 1 : 0);
    q.addBindValue(t->notes());
    q.addBindValue(now);
    q.addBindValue(now);
    if (!q.exec()) return false;
    t->setId(q.lastInsertId().toInt());
    t->setCreatedAt(now);
    t->setUpdatedAt(now);
    return true;
}

bool TemplateRepo::update(RelayTemplate *t)
{
    if (!t || t->id() < 0) return false;
    QDateTime now = QDateTime::currentDateTime();
    auto q = Database::instance()->prepare(R"(
        UPDATE relay_template SET
            code=?, model_name=?, voltage_type=?, coil_voltage=?, contact_groups=?,
            manufacturer=?, rated_voltage=?, rated_current=?, status=?, notes=?, updated_at=?
        WHERE relay_template_id=?
    )");
    q.addBindValue(t->code());
    q.addBindValue(t->modelName());
    q.addBindValue(t->voltageType());
    q.addBindValue(t->coilVoltage());
    q.addBindValue(t->contactGroups());
    q.addBindValue(t->manufacturer());
    q.addBindValue(t->ratedVoltage());
    q.addBindValue(t->ratedCurrent());
    q.addBindValue(t->status() == "ACTIVE" ? 1 : 0);
    q.addBindValue(t->notes());
    q.addBindValue(now);
    q.addBindValue(t->id());
    if (!q.exec()) return false;
    t->setUpdatedAt(now);
    return true;
}

bool TemplateRepo::remove(int id)
{
    auto q = Database::instance()->prepare("DELETE FROM relay_template WHERE relay_template_id=?");
    q.addBindValue(id);
    return q.exec();
}

RelayTemplate *TemplateRepo::getById(int id, QObject *parent)
{
    auto q = Database::instance()->prepare("SELECT * FROM relay_template WHERE relay_template_id=?");
    q.addBindValue(id);
    if (!q.exec() || !q.next()) return nullptr;
    auto *t = fromRow(q, parent);
    hydrateThresholds(t);
    return t;
}

QList<RelayTemplate *> TemplateRepo::list(const QString &keyword, int offset, int limit, QObject *parent)
{
    return listFiltered(keyword, QString(), 0, offset, limit, parent);
}

QList<RelayTemplate *> TemplateRepo::listFiltered(
    const QString &keyword, const QString &voltageType, int contactGroups,
    int offset, int limit, QObject *parent)
{
    QList<RelayTemplate *> out;
    QStringList conds;
    if (!keyword.isEmpty())     conds << "(code LIKE ? OR model_name LIKE ? OR manufacturer LIKE ?)";
    if (!voltageType.isEmpty()) conds << "voltage_type=?";
    if (contactGroups > 0)      conds << "contact_groups=?";

    QString sql = "SELECT * FROM relay_template";
    if (!conds.isEmpty()) sql += " WHERE " + conds.join(" AND ");
    sql += " ORDER BY updated_at DESC LIMIT ? OFFSET ?";

    auto q = Database::instance()->prepare(sql);
    if (!keyword.isEmpty()) {
        const QString pat = "%" + keyword + "%";
        q.addBindValue(pat); q.addBindValue(pat); q.addBindValue(pat);
    }
    if (!voltageType.isEmpty()) q.addBindValue(voltageType);
    if (contactGroups > 0)      q.addBindValue(contactGroups);
    q.addBindValue(limit);
    q.addBindValue(offset);
    if (!q.exec()) return out;
    while (q.next()) {
        auto *t = fromRow(q, parent);
        hydrateThresholds(t);
        out << t;
    }
    return out;
}

int TemplateRepo::count(const QString &keyword)
{
    return countFiltered(keyword, QString(), 0);
}

int TemplateRepo::countFiltered(const QString &keyword, const QString &voltageType, int contactGroups)
{
    QStringList conds;
    if (!keyword.isEmpty())     conds << "(code LIKE ? OR model_name LIKE ? OR manufacturer LIKE ?)";
    if (!voltageType.isEmpty()) conds << "voltage_type=?";
    if (contactGroups > 0)      conds << "contact_groups=?";

    QString sql = "SELECT COUNT(*) FROM relay_template";
    if (!conds.isEmpty()) sql += " WHERE " + conds.join(" AND ");

    auto q = Database::instance()->prepare(sql);
    if (!keyword.isEmpty()) {
        const QString pat = "%" + keyword + "%";
        q.addBindValue(pat); q.addBindValue(pat); q.addBindValue(pat);
    }
    if (!voltageType.isEmpty()) q.addBindValue(voltageType);
    if (contactGroups > 0)      q.addBindValue(contactGroups);
    if (!q.exec() || !q.next()) return 0;
    return q.value(0).toInt();
}

QList<RelayTemplate *> TemplateRepo::all(QObject *parent)
{
    return list(QString(), 0, 1000, parent);
}

// ───── template_item 基础定义表 ───────────────────────────────────────────
QList<TemplateItem *> TemplateRepo::listItemDefs(QObject *parent)
{
    QList<TemplateItem *> out;
    auto q = Database::instance()->prepare(
        "SELECT * FROM template_item ORDER BY item_bit ASC");
    if (!q.exec()) return out;
    while (q.next()) {
        auto *it = new TemplateItem(parent);
        it->setId(q.value("template_item_id").toInt());
        it->setItemBit(q.value("item_bit").toInt());
        it->setItemName(q.value("item_name").toString());
        it->setUnit(q.value("unit").toString());
        if (q.value("std_min").isNull()) it->clearStdMin();
        else                              it->setStdMin(q.value("std_min").toDouble());
        if (q.value("std_max").isNull()) it->clearStdMax();
        else                              it->setStdMax(q.value("std_max").toDouble());
        it->setDescription(q.value("description").toString());
        it->setStatus(q.value("status").toInt() != 0);
        out << it;
    }
    return out;
}

// ───── template_item_link 中间表（型号指标配置）────────────────────────────
QList<TemplateItemConfig *> TemplateRepo::listItemConfigs(int templateId, QObject *parent)
{
    QList<TemplateItemConfig *> out;
    auto q = Database::instance()->prepare(R"(
        SELECT l.link_id, l.relay_template_id, l.template_item_id,
               l.channel, l.std_min, l.std_max, l.enabled, l.required,
               i.item_bit, i.item_name, i.unit
        FROM template_item_link l
        JOIN template_item i ON l.template_item_id = i.template_item_id
        WHERE l.relay_template_id=?
        ORDER BY i.item_bit ASC, l.channel ASC
    )");
    q.addBindValue(templateId);
    if (!q.exec()) return out;
    while (q.next()) {
        auto *it = new TemplateItemConfig(parent);
        it->setLinkId(q.value("link_id").toInt());
        it->setRelayTemplateId(q.value("relay_template_id").toInt());
        it->setDefId(q.value("template_item_id").toInt());
        it->setItemBit(q.value("item_bit").toInt());
        it->setItemName(q.value("item_name").toString());
        it->setChannel(q.value("channel").toString());
        it->setUnit(q.value("unit").toString());
        if (q.value("std_min").isNull()) it->clearStdMin();
        else                              it->setStdMin(q.value("std_min").toDouble());
        if (q.value("std_max").isNull()) it->clearStdMax();
        else                              it->setStdMax(q.value("std_max").toDouble());
        it->setEnabled(q.value("enabled").toInt() != 0);
        it->setRequired(q.value("required").toInt() != 0);
        out << it;
    }
    return out;
}

bool TemplateRepo::replaceItemConfigs(int templateId, const QList<TemplateItemConfig *> &items)
{
    // 预加载 item_bit → template_item_id 映射（供 UI 层未传 defId 时自动补齐）
    QHash<int, int> bitToDefId;
    {
        auto defs = listItemDefs();
        for (auto *d : defs) bitToDefId[d->itemBit()] = d->id();
        qDeleteAll(defs);
    }

    auto *db = Database::instance();
    if (!db->transaction()) return false;

    // 1. 清空旧行
    {
        auto del = db->prepare("DELETE FROM template_item_link WHERE relay_template_id=?");
        del.addBindValue(templateId);
        if (!del.exec()) { db->rollback(); return false; }
    }

    // 2. 批量插入新行
    auto ins = db->prepare(R"(
        INSERT INTO template_item_link
        (relay_template_id, template_item_id, channel, std_min, std_max, enabled, required)
        VALUES (?,?,?,?,?,?,?)
    )");
    for (auto *it : items) {
        if (!it) continue;
        int defId = it->defId() > 0 ? it->defId() : bitToDefId.value(it->itemBit(), -1);
        if (defId < 0) continue; // 无效的指标位，跳过
        ins.bindValue(0, templateId);
        ins.bindValue(1, defId);
        ins.bindValue(2, it->channel());
        ins.bindValue(3, it->hasMin() ? QVariant(it->stdMin()) : QVariant());
        ins.bindValue(4, it->hasMax() ? QVariant(it->stdMax()) : QVariant());
        ins.bindValue(5, it->enabled()  ? 1 : 0);
        ins.bindValue(6, it->required() ? 1 : 0);
        if (!ins.exec()) { db->rollback(); return false; }
    }

    return db->commit();
}

// ───── template_case_link 关联表 ──────────────────────────────────────────
QList<int> TemplateRepo::caseLinkIds(int templateId)
{
    QList<int> out;
    auto q = Database::instance()->prepare(
        "SELECT test_case_id FROM template_case_link "
        "WHERE relay_template_id=? ORDER BY test_case_id");
    q.addBindValue(templateId);
    if (!q.exec()) return out;
    while (q.next()) out << q.value(0).toInt();
    return out;
}

bool TemplateRepo::setCaseLinks(int templateId, const QList<int> &caseIds)
{
    auto *db = Database::instance();
    if (!db->transaction()) return false;

    {
        auto del = db->prepare("DELETE FROM template_case_link WHERE relay_template_id=?");
        del.addBindValue(templateId);
        if (!del.exec()) { db->rollback(); return false; }
    }

    auto ins = db->prepare(
        "INSERT OR IGNORE INTO template_case_link (relay_template_id, test_case_id) VALUES (?,?)");
    for (int cid : caseIds) {
        ins.bindValue(0, templateId);
        ins.bindValue(1, cid);
        if (!ins.exec()) { db->rollback(); return false; }
    }

    return db->commit();
}

QList<TemplateCaseMetricSelection> TemplateRepo::caseMetricSelections(
    int templateId, int caseId)
{
    QList<TemplateCaseMetricSelection> out;
    auto q = Database::instance()->prepare(R"(
        SELECT i.item_bit, i.item_name, l.channel
        FROM template_case_item_link l
        JOIN template_item i ON i.template_item_id=l.template_item_id
        WHERE l.relay_template_id=? AND l.test_case_id=?
        ORDER BY i.item_bit, l.channel
    )");
    q.addBindValue(templateId);
    q.addBindValue(caseId);
    if (!q.exec()) return out;
    while (q.next()) {
        TemplateCaseMetricSelection selection;
        selection.itemBit = q.value(0).toInt();
        selection.name = q.value(1).toString();
        selection.channel = q.value(2).toString();
        out << selection;
    }
    return out;
}

bool TemplateRepo::replaceCaseMetricSelections(
    int templateId, int caseId,
    const QList<TemplateCaseMetricSelection> &selections)
{
    auto *db = Database::instance();
    if (!db->transaction()) return false;

    auto del = db->prepare(
        "DELETE FROM template_case_item_link "
        "WHERE relay_template_id=? AND test_case_id=?");
    del.addBindValue(templateId);
    del.addBindValue(caseId);
    if (!del.exec()) { db->rollback(); return false; }

    auto ins = db->prepare(R"(
        INSERT OR IGNORE INTO template_case_item_link
            (relay_template_id, test_case_id, template_item_id, channel)
        SELECT ?, ?, l.template_item_id, l.channel
        FROM template_item_link l
        JOIN template_item i ON i.template_item_id=l.template_item_id
        WHERE l.relay_template_id=? AND i.item_bit=?
          AND l.channel=? AND l.enabled=1
    )");
    for (const auto &selection : selections) {
        ins.bindValue(0, templateId);
        ins.bindValue(1, caseId);
        ins.bindValue(2, templateId);
        ins.bindValue(3, selection.itemBit);
        ins.bindValue(4, selection.channel.trimmed().toUpper());
        if (!ins.exec()) { db->rollback(); return false; }
    }
    return db->commit();
}

// ───── 从 template_item_link 填充 RelayTemplate 的计算属性 ─────────────────
void TemplateRepo::hydrateThresholds(RelayTemplate *t)
{
    if (!t || t->id() < 0) return;

    int enaMask = 0, reqMask = 0;
    auto items = listItemConfigs(t->id(), t);
    for (auto *it : items) {
        if (!it) continue;
        if (it->enabled())  enaMask |= (1 << it->itemBit());
        if (it->required()) reqMask |= (1 << it->itemBit());

        switch (it->itemBit()) {
        case 0: // COIL_POWER
            if (it->hasMax()) t->setPowerMax(it->stdMax());
            break;
        case 1: // COIL_IMPEDANCE
            if (it->hasMin()) t->setCoilRMin(it->stdMin());
            if (it->hasMax()) t->setCoilRMax(it->stdMax());
            break;
        case 2: // PICKUP_VOLTAGE
            if (it->hasMax()) t->setPickupVMax(it->stdMax());
            break;
        case 3: // HOLD_VOLTAGE
            if (it->hasMax()) t->setHoldVoltage(it->stdMax());
            break;
        case 4: // RELEASE_VOLTAGE
            if (it->hasMin()) t->setReturnVMin(it->stdMin());
            break;
        case 5: // CONTACT_RESIST
            if (it->channel() == "NC" && it->hasMax()) t->setContactRMaxNc(it->stdMax());
            if (it->channel() == "NO" && it->hasMax()) t->setContactRMaxNo(it->stdMax());
            break;
        case 6: // PICKUP_TIME
            if (it->hasMax()) t->setPickupTimeMaxMs(it->stdMax());
            break;
        case 7: // RELEASE_TIME
            if (it->hasMax()) t->setReturnTimeMaxMs(it->stdMax());
            break;
        case 8: // BOUNCE_TIME
            break;
        }
    }
    t->setEnabledItems(enaMask);
    t->setRequiredItems(reqMask);
    qDeleteAll(items);
}
