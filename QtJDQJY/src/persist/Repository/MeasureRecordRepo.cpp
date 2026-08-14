/**
 * @file MeasureRecordRepo.cpp
 * @brief measure_record测量结果仓储实现。
 */
#include "MeasureRecordRepo.h"

#include "model/MeasureRecord.h"
#include "persist/DaoHelper.h"
#include "persist/Database.h"
#include "persist/TransactionGuard.h"

#include <QSqlQuery>
#include <QMetaType>
#include <QVariant>

namespace {

/**
 * @brief 将Qt的null字符串归一化为空字符串，满足数据库NOT NULL字段约束。
 * @param value 待写入的字符串。
 * @return null字符串返回非null空串，其他字符串保持不变。
 */
QString nonNullText(const QString &value)
{
    return value.isNull() ? QStringLiteral("") : value;
}

/**
 * @brief 将可选阈值转换为SQLite浮点值或带类型的NULL。
 * @param value 业务层可选阈值。
 * @return 有值时返回浮点数，否则返回Qt 6 SQL驱动可识别的NULL。
 */
QVariant optionalNumber(const std::optional<double> &value)
{
    return value.has_value()
               ? QVariant(*value)
               : QVariant(QMetaType::fromType<double>());
}

/** @brief 将当前SQL行转换为MeasureRecord值对象。 */
MeasureRecord recordFromQuery(const QSqlQuery &query)
{
    MeasureRecord record;
    record.setId(query.value("measure_record_id").toLongLong());
    record.setSubTaskId(query.value("sub_task_id").toString());
    record.setTemplateLinkId(query.value("template_link_id").isNull()
                                 ? -1 : query.value("template_link_id").toInt());
    record.setCycleNo(query.value("cycle_no").toInt());
    record.setItemBit(query.value("item_bit").toInt());
    record.setChannel(query.value("channel").toString());
    record.setItemName(query.value("item_name").toString());
    record.setUnit(query.value("unit").toString());
    if (!query.value("std_min_snap").isNull())
        record.setMinimum(query.value("std_min_snap").toDouble());
    if (!query.value("std_max_snap").isNull())
        record.setMaximum(query.value("std_max_snap").toDouble());
    record.setValue(query.value("value").toDouble());
    record.setValid(query.value("valid").toInt() != 0);
    record.setOutcome(testOutcomeFromText(query.value("result").toString()));
    record.setSlot(query.value("slot").toInt());
    record.setTimestampUs(query.value("timestamp_us").toUInt());
    record.setFaultFlags(query.value("fault_flags").toUInt());
    record.setCreatedAt(query.value("created_at").toDateTime());
    return record;
}

/** @brief 执行单条INSERT；由调用方决定是否处于外层事务。 */
bool insertOne(MeasureRecord *record)
{
    if (!record || record->subTaskId().isEmpty() || record->cycleNo() < 1
        || record->itemBit() < 0 || record->itemBit() > 11
        || record->itemName().isEmpty()) {
        return false;
    }

    QSqlQuery query = Database::instance()->prepare(
        "INSERT INTO measure_record"
        " (sub_task_id, template_link_id, cycle_no, item_bit, channel, item_name, unit,"
        "  std_min_snap, std_max_snap, value, valid, result, slot, timestamp_us, fault_flags)"
        " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    query.addBindValue(record->subTaskId());
    query.addBindValue(DaoHelper::nullIfNeg(record->templateLinkId()));
    query.addBindValue(record->cycleNo());
    query.addBindValue(record->itemBit());
    query.addBindValue(nonNullText(record->channel()));
    query.addBindValue(record->itemName());
    query.addBindValue(nonNullText(record->unit()));
    query.addBindValue(optionalNumber(record->minimum()));
    query.addBindValue(optionalNumber(record->maximum()));
    query.addBindValue(record->valid()
                           ? QVariant(record->value())
                           : QVariant(QMetaType::fromType<double>()));
    query.addBindValue(DaoHelper::bool01(record->valid()));
    query.addBindValue(testOutcomeToText(record->outcome()));
    query.addBindValue(record->slot());
    query.addBindValue(record->timestampUs());
    query.addBindValue(record->faultFlags());
    if (!query.exec()) {
        DaoHelper::logQueryError(QStringLiteral("INSERT_MEASURE_RECORD"),
                                 query.lastQuery(), query);
        return false;
    }
    record->setId(query.lastInsertId().toLongLong());
    return true;
}

} // namespace

bool MeasureRecordRepo::insert(MeasureRecord *record)
{
    return insertOne(record);
}

bool MeasureRecordRepo::insertBatch(const QList<MeasureRecord *> &records)
{
    if (records.isEmpty())
        return true;
    QList<qint64> originalIds;
    originalIds.reserve(records.size());
    for (const MeasureRecord *record : records)
        originalIds.append(record ? record->id() : -1);

    TransactionGuard transaction(Database::instance());
    if (!transaction)
        return false;
    for (qsizetype index = 0; index < records.size(); ++index) {
        MeasureRecord *record = records.at(index);
        if (!insertOne(record)) {
            transaction.rollback();
            for (qsizetype restoreIndex = 0; restoreIndex < records.size(); ++restoreIndex) {
                if (records.at(restoreIndex))
                    records.at(restoreIndex)->setId(originalIds.at(restoreIndex));
            }
            return false;
        }
    }
    if (transaction.commit())
        return true;
    for (qsizetype index = 0; index < records.size(); ++index) {
        if (records.at(index))
            records.at(index)->setId(originalIds.at(index));
    }
    return false;
}

bool MeasureRecordRepo::findById(qint64 id, MeasureRecord *output)
{
    if (id < 0 || !output)
        return false;
    QSqlQuery query = Database::instance()->prepare(
        "SELECT measure_record_id, sub_task_id, template_link_id, cycle_no, item_bit,"
        " channel, item_name, unit, std_min_snap, std_max_snap, value, valid, result,"
        " slot, timestamp_us, fault_flags, created_at FROM measure_record WHERE measure_record_id=?");
    query.addBindValue(id);
    if (!query.exec()) {
        DaoHelper::logQueryError(QStringLiteral("FIND_MEASURE_RECORD"),
                                 query.lastQuery(), query);
        return false;
    }
    if (!query.next())
        return false;
    *output = recordFromQuery(query);
    return true;
}

QList<MeasureRecord> MeasureRecordRepo::findBySubTask(const QString &subTaskId)
{
    return DaoHelper::queryRows(
        Database::instance(),
        "SELECT measure_record_id, sub_task_id, template_link_id, cycle_no, item_bit,"
        " channel, item_name, unit, std_min_snap, std_max_snap, value, valid, result,"
        " slot, timestamp_us, fault_flags, created_at FROM measure_record"
        " WHERE sub_task_id=? ORDER BY cycle_no, item_bit, channel, measure_record_id",
        {subTaskId},
        [](const QSqlQuery &query) { return recordFromQuery(query); });
}

QList<qint64> MeasureRecordRepo::idsBySlot(int slot)
{
    return DaoHelper::queryRows(
        Database::instance(),
        "SELECT measure_record_id FROM measure_record"
        " WHERE slot=? ORDER BY measure_record_id",
        {slot},
        [](const QSqlQuery &query) { return query.value(0).toLongLong(); });
}
