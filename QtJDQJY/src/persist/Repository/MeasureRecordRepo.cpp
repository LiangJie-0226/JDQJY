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
#include <QSqlRecord>
#include <QVariant>
#include <optional>
#include <utility>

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

/** @brief 所有读取查询共用的列清单；顺序与 Column 枚举一致。 */
constexpr char kSelectColumns[] =
    "measure_record_id, sub_task_id, template_link_id, cycle_no, item_bit,"
    " channel, item_name, unit, std_min_snap, std_max_snap, value, valid, result,"
    " slot, timestamp_us, fault_flags, created_at";

enum Column {
    ColId, ColSubTask, ColLink, ColCycle, ColItemBit, ColChannel, ColItemName, ColUnit,
    ColMin, ColMax, ColValue, ColValid, ColResult, ColSlot, ColTimestamp, ColFaults,
    ColCreatedAt, ColumnCount
};

/**
 * @brief 一次查询中各列的下标。
 *
 * 列名每个结果集只解析一次，避免逐行取值时每行都按名字查找。
 */
class RecordColumns {
public:
    explicit RecordColumns(const QSqlQuery &query) {
        const char *const names[ColumnCount] = {
            "measure_record_id", "sub_task_id", "template_link_id", "cycle_no", "item_bit",
            "channel", "item_name", "unit", "std_min_snap", "std_max_snap", "value", "valid",
            "result", "slot", "timestamp_us", "fault_flags", "created_at"};
        const QSqlRecord record = query.record();
        for (int column = 0; column < ColumnCount; ++column)
            m_index[column] = record.indexOf(QLatin1String(names[column]));
    }

    int at(int column) const { return m_index[column]; }

private:
    int m_index[ColumnCount] = {};
};

/** @brief 将当前SQL行转换为MeasureRecord值对象。 */
MeasureRecord recordFromQuery(const QSqlQuery &query, const RecordColumns &columns)
{
    const auto value = [&query, &columns](int column) {
        return query.value(columns.at(column));
    };
    MeasureRecord record;
    record.setId(value(ColId).toLongLong());
    record.setSubTaskId(value(ColSubTask).toString());
    record.setTemplateLinkId(value(ColLink).isNull() ? -1 : value(ColLink).toInt());
    record.setCycleNo(value(ColCycle).toInt());
    record.setItemBit(value(ColItemBit).toInt());
    record.setChannel(value(ColChannel).toString());
    record.setItemName(value(ColItemName).toString());
    record.setUnit(value(ColUnit).toString());
    if (!value(ColMin).isNull())
        record.setMinimum(value(ColMin).toDouble());
    if (!value(ColMax).isNull())
        record.setMaximum(value(ColMax).toDouble());
    record.setValue(value(ColValue).toDouble());
    record.setValid(value(ColValid).toInt() != 0);
    record.setOutcome(testOutcomeFromText(value(ColResult).toString()));
    record.setSlot(value(ColSlot).toInt());
    record.setTimestampUs(value(ColTimestamp).toUInt());
    record.setFaultFlags(value(ColFaults).toUInt());
    record.setCreatedAt(value(ColCreatedAt).toDateTime());
    return record;
}

QSqlQuery prepareInsert(Database *database)
{
    return database->prepare(
        "INSERT INTO measure_record"
        " (sub_task_id, template_link_id, cycle_no, item_bit, channel, item_name, unit,"
        "  std_min_snap, std_max_snap, value, valid, result, slot, timestamp_us, fault_flags)"
        " SELECT ?, (SELECT link_id FROM template_item_link WHERE link_id=?),"
        " ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?"
        " WHERE NOT EXISTS (SELECT 1 FROM archive_batch a"
        " JOIN sub_task st ON st.calib_task_id=a.batch_id WHERE st.sub_task_id=?)");
}

/** @brief 执行单条INSERT；由调用方决定是否处于外层事务。 */
bool insertOne(MeasureRecord *record, QSqlQuery &query)
{
    if (!record || record->subTaskId().isEmpty() || record->cycleNo() < 1
        || record->itemBit() < 0 || record->itemBit() > 11
        || record->itemName().isEmpty()) {
        return false;
    }

    query.bindValue(0, record->subTaskId());
    query.bindValue(1, DaoHelper::nullIfNeg(record->templateLinkId()));
    query.bindValue(2, record->cycleNo());
    query.bindValue(3, record->itemBit());
    query.bindValue(4, nonNullText(record->channel()));
    query.bindValue(5, record->itemName());
    query.bindValue(6, nonNullText(record->unit()));
    query.bindValue(7, optionalNumber(record->minimum()));
    query.bindValue(8, optionalNumber(record->maximum()));
    query.bindValue(9, record->valid()
                           ? QVariant(record->value())
                           : QVariant(QMetaType::fromType<double>()));
    query.bindValue(10, DaoHelper::bool01(record->valid()));
    query.bindValue(11, testOutcomeToText(record->outcome()));
    query.bindValue(12, record->slot());
    query.bindValue(13, record->timestampUs());
    query.bindValue(14, record->faultFlags());
    query.bindValue(15, record->subTaskId());
    if (!query.exec()) {
        DaoHelper::logQueryError(QStringLiteral("INSERT_MEASURE_RECORD"),
                                 query.lastQuery(), query);
        return false;
    }
    if (query.numRowsAffected() != 1)
        return false;
    record->setId(query.lastInsertId().toLongLong());
    return true;
}

} // namespace

bool MeasureRecordRepo::insert(MeasureRecord *record)
{
    auto query = prepareInsert(Database::instance());
    return insertOne(record, query);
}

bool MeasureRecordRepo::insertBatch(const QList<MeasureRecord *> &records, Database *source)
{
    if (records.isEmpty())
        return true;
    QList<qint64> originalIds;
    originalIds.reserve(records.size());
    for (const MeasureRecord *record : records)
        originalIds.append(record ? record->id() : -1);

    Database *database = source ? source : Database::instance();
    TransactionGuard transaction(database);
    if (!transaction)
        return false;
    auto query = prepareInsert(database);
    for (qsizetype index = 0; index < records.size(); ++index) {
        MeasureRecord *record = records.at(index);
        if (!insertOne(record, query)) {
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
        QStringLiteral("SELECT ") + QLatin1String(kSelectColumns)
        + QStringLiteral(" FROM measure_record WHERE measure_record_id=?"));
    query.addBindValue(id);
    if (!query.exec()) {
        DaoHelper::logQueryError(QStringLiteral("FIND_MEASURE_RECORD"),
                                 query.lastQuery(), query);
        return false;
    }
    if (!query.next())
        return false;
    *output = recordFromQuery(query, RecordColumns(query));
    return true;
}

QList<MeasureRecord> MeasureRecordRepo::findBySubTask(const QString &subTaskId, Database *source)
{
    return DaoHelper::queryRows(
        (source ? source : Database::instance()),
        QStringLiteral("SELECT ") + QLatin1String(kSelectColumns)
            + QStringLiteral(" FROM measure_record"
                              " WHERE sub_task_id=? ORDER BY cycle_no, item_bit, channel, measure_record_id"),
        {subTaskId},
        [columns = std::optional<RecordColumns>()](const QSqlQuery &query) mutable {
            if (!columns)
                columns.emplace(query);
            return recordFromQuery(query, *columns);
        });
}

QHash<int, QHash<int, MeasureCycleSummary>> MeasureRecordRepo::summarizeBySubTask(
    const QString &subTaskId, Database *source, bool *ok)
{
    if (ok) *ok = false;
    /*
     * 与逐条统计保持一致：空轮次记为 0，规则外键为空时用任务规则快照匹配；valid 为空视为无效；
     * 通道只在非空且不是 ALL 时计入去重。
     */
    QSqlQuery query = (source ? source : Database::instance())->prepare(QStringLiteral(
        "SELECT COALESCE(m.cycle_no,0),"
        " COALESCE(m.template_link_id, (SELECT r.template_link_id FROM sub_task_metric_rule r"
        " WHERE r.sub_task_id=m.sub_task_id AND r.item_bit=m.item_bit"
        " AND (r.channel='' OR r.channel=(CASE WHEN m.item_bit=5 THEN substr(m.channel,1,2)"
        " ELSE m.channel END) COLLATE NOCASE)"
        " ORDER BY r.channel<>'' DESC LIMIT 1), -1) AS frozen_link_id, COUNT(*),"
        " COUNT(DISTINCT CASE WHEN channel<>'' AND channel<>'ALL' THEN channel END),"
        " SUM(CASE WHEN COALESCE(valid,0)=0 OR COALESCE(result,'')<>'PASS' THEN 1 ELSE 0 END)"
        " FROM measure_record m WHERE m.sub_task_id=?"
        " GROUP BY COALESCE(m.cycle_no,0),frozen_link_id"));
    query.addBindValue(subTaskId);
    if (!query.exec()) {
        DaoHelper::logQueryError(QStringLiteral("SUMMARIZE_MEASURE_RECORDS"),
                                 query.lastQuery(), query);
        return {};
    }
    QHash<int, QHash<int, MeasureCycleSummary>> result;
    while (query.next()) {
        MeasureCycleSummary summary;
        summary.count = query.value(2).toInt();
        summary.channelCount = query.value(3).toInt();
        summary.passed = query.value(4).toInt() == 0;
        result[query.value(0).toInt()].insert(query.value(1).toInt(), summary);
    }
    if (query.lastError().isValid()) return {};
    if (ok) *ok = true;
    return result;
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

bool MeasureRecordRepo::findAfter(const QString &subTaskId, qint64 afterId,
                                 QList<MeasureRecord> *records)
{
    if (!records)
        return false;
    QSqlQuery query = Database::instance()->prepare(
        QStringLiteral("SELECT ") + QLatin1String(kSelectColumns)
        + QStringLiteral(" FROM measure_record WHERE sub_task_id=?"
                         " AND measure_record_id>? ORDER BY measure_record_id"));
    query.addBindValue(subTaskId);
    query.addBindValue(afterId);
    if (!query.exec()) {
        DaoHelper::logQueryError(QStringLiteral("FIND_NEW_MEASURE_RECORDS"),
                                 query.lastQuery(), query);
        return false;
    }
    const RecordColumns columns(query);
    QList<MeasureRecord> result;
    while (query.next())
        result.append(recordFromQuery(query, columns));
    *records = std::move(result);
    return true;
}


bool MeasureRecordRepo::insertRecoverableBatch(const QList<MeasureRecord *> &records,
    const QString &journalId, qint64 firstSequence, Database *source, QString *error)
{
    const auto fail = [error](const QString &text) { if (error) *error = text; return false; };
    if (!source || journalId.isEmpty() || firstSequence < 1 || records.isEmpty())
        return fail(QStringLiteral("恢复批次参数无效"));
    TransactionGuard transaction(source);
    if (!transaction) return fail(source->lastError());
    auto checkpoint = source->prepare("SELECT last_sequence FROM measurement_ingest_checkpoint WHERE journal_id=?");
    checkpoint.addBindValue(journalId);
    if (!checkpoint.exec()) return fail(checkpoint.lastError().text());
    const qint64 committed = checkpoint.next() ? checkpoint.value(0).toLongLong() : 0;
    checkpoint.finish();
    if (firstSequence > committed + 1) return fail(QStringLiteral("测量暂存序号不连续，拒绝跳过记录"));
    const qint64 lastSequence = firstSequence + records.size() - 1;
    if (lastSequence <= committed) return transaction.commit();
    auto query = prepareInsert(source);
    // A replay may overlap the committed prefix. Preserve IDs until the whole transaction commits.
    QList<qint64> originalIds;
    for (const auto *record : records) originalIds.append(record ? record->id() : -1);
    const auto restore = [&] { for (qsizetype i = 0; i < records.size(); ++i)
        if (records.at(i)) records.at(i)->setId(originalIds.at(i)); };
    for (qsizetype i = qMax<qint64>(0, committed - firstSequence + 1); i < records.size(); ++i) {
        if (!insertOne(records.at(i), query)) {
            restore(); return fail(QStringLiteral("测量恢复写入失败，整个片段已回滚"));
        }
    }
    auto update = source->prepare("INSERT INTO measurement_ingest_checkpoint VALUES(?,?) "
        "ON CONFLICT(journal_id) DO UPDATE SET last_sequence=excluded.last_sequence");
    update.addBindValue(journalId); update.addBindValue(lastSequence);
    if (!update.exec() || !transaction.commit()) {
        restore(); return fail(QStringLiteral("测量提交水位保存失败：%1").arg(update.lastError().text()));
    }
    return true;
}
