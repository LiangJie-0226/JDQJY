/**
 * @file MeasureRecordRepo.cpp
 * @brief MeasureRecordRepo 实现：measure_record 表 CRUD（含槽位 slot）。
 *
 * Author : LiangJie
 * Created: 2026-08-08
 */
#include "MeasureRecordRepo.h"
#include "model/MeasureRecord.h"
#include "persist/Database.h"

#include <QSqlQuery>
#include <QVariant>
#include <QDateTime>

qint64 MeasureRecordRepo::insert(MeasureRecord *rec)
{
    if (!rec) return -1;
    auto q = Database::instance()->prepare(R"(
        INSERT INTO measure_record
        (sub_task_id, template_link_id, cycle_no, item_name, unit,
         std_min_snap, std_max_snap, value, result, slot)
        VALUES (?,?,?,?,?,?,?,?,?,?)
    )");
    q.addBindValue(rec->subTaskId());
    q.addBindValue(rec->templateLinkId() < 0 ? QVariant(QVariant::Invalid)
                                             : QVariant(rec->templateLinkId()));
    q.addBindValue(rec->cycleNo());
    q.addBindValue(rec->itemName());
    q.addBindValue(rec->unit());
    q.addBindValue(rec->stdMin());
    q.addBindValue(rec->stdMax());
    q.addBindValue(rec->value());
    q.addBindValue(rec->result());
    q.addBindValue(rec->slot());
    if (!q.exec()) return -1;
    const qint64 id = q.lastInsertId().toLongLong();
    rec->setId(id);
    return id;
}

bool MeasureRecordRepo::getById(qint64 id, MeasureRecord *out)
{
    if (!out || id < 0) return false;
    auto q = Database::instance()->prepare(
        "SELECT * FROM measure_record WHERE measure_record_id = ?");
    q.addBindValue(id);
    if (!q.exec() || !q.next()) return false;
    out->setId(id);
    out->setSubTaskId(q.value("sub_task_id").toString());
    out->setTemplateLinkId(q.value("template_link_id").isNull()
                               ? -1 : q.value("template_link_id").toInt());
    out->setCycleNo(q.value("cycle_no").toInt());
    out->setItemName(q.value("item_name").toString());
    out->setUnit(q.value("unit").toString());
    out->setStdMin(q.value("std_min_snap").toDouble());
    out->setStdMax(q.value("std_max_snap").toDouble());
    out->setValue(q.value("value").toDouble());
    out->setResult(q.value("result").toString());
    out->setSlot(q.value("slot").toInt());
    return true;
}

QList<MeasureRecord *> MeasureRecordRepo::listBySubTask(const QString &subTaskId, QObject *parent)
{
    QList<MeasureRecord *> list;
    auto q = Database::instance()->prepare(R"(
        SELECT * FROM measure_record
        WHERE sub_task_id = ? ORDER BY cycle_no, measure_record_id
    )");
    q.addBindValue(subTaskId);
    if (!q.exec()) return list;
    while (q.next()) {
        auto *r = new MeasureRecord(parent);
        r->setId(q.value("measure_record_id").toLongLong());
        r->setSubTaskId(q.value("sub_task_id").toString());
        r->setTemplateLinkId(q.value("template_link_id").isNull()
                                 ? -1 : q.value("template_link_id").toInt());
        r->setCycleNo(q.value("cycle_no").toInt());
        r->setItemName(q.value("item_name").toString());
        r->setUnit(q.value("unit").toString());
        r->setStdMin(q.value("std_min_snap").toDouble());
        r->setStdMax(q.value("std_max_snap").toDouble());
        r->setValue(q.value("value").toDouble());
        r->setResult(q.value("result").toString());
        r->setSlot(q.value("slot").toInt());
        list.append(r);
    }
    return list;
}

QList<qint64> MeasureRecordRepo::idsBySlot(int slot)
{
    QList<qint64> ids;
    auto q = Database::instance()->prepare(R"(
        SELECT measure_record_id FROM measure_record WHERE slot = ? ORDER BY measure_record_id
    )");
    q.addBindValue(slot);
    if (q.exec()) while (q.next()) ids.append(q.value(0).toLongLong());
    return ids;
}
