/** @file ArchiveService.cpp @brief 从一致性只读快照生成完整批次归档。 */
#include "ArchiveService.h"
#include "persist/Database.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUrl>
#include <QUuid>
#include <utility>
#include <QCryptographicHash>
#include <QDateTime>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QSaveFile>
#include <functional>

namespace {
QString connectionName()
{
    return QStringLiteral("Archive-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
}

bool fail(QString *error, const QString &message)
{
    if (error) *error = message;
    return false;
}

QString fileDigest(const QString &path)
{
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file))
        return {};
    return QString::fromLatin1(hash.result().toHex());
}

/** @brief 已校验文件的缓存项；大小和修改时间都没变时，认为文件内容没有变化。 */
struct VerifiedFile
{
    qint64 size = -1;
    QDateTime modified;
    QString digest;
    ArchiveInfo info;
    bool verified = false;
};

/* 有意不释放：归档读取可能发生在后台线程，缓存须活到所有线程结束之后。 */
QMutex &cacheMutex()
{
    static QMutex *mutex = new QMutex;
    return *mutex;
}

QHash<QString, VerifiedFile> &cacheMap()
{
    static auto *cache = new QHash<QString, VerifiedFile>;
    return *cache;
}

bool fileStamp(const QString &path, qint64 *size, QDateTime *modified)
{
    const QFileInfo info(path);
    if (!info.isFile())
        return false;
    *size = info.size();
    *modified = info.lastModified();
    return true;
}

/** @brief 取出与文件当前大小、修改时间都吻合的缓存项；没有则返回false。 */
bool lookup(const QString &key, qint64 size, const QDateTime &modified, VerifiedFile *entry)
{
    const QMutexLocker lock(&cacheMutex());
    const auto it = cacheMap().constFind(key);
    if (it == cacheMap().cend() || it->size != size || it->modified != modified)
        return false;
    *entry = *it;
    return true;
}

/** @brief 文件在校验或摘要计算期间没有变化时才写入缓存；文件已变则丢弃旧项。 */
void remember(const QString &key, qint64 size, const QDateTime &modified,
              const std::function<void(VerifiedFile &)> &fill)
{
    qint64 sizeAfter = -1;
    QDateTime modifiedAfter;
    if (!fileStamp(key, &sizeAfter, &modifiedAfter)
        || sizeAfter != size || modifiedAfter != modified) {
        return;
    }
    const QMutexLocker lock(&cacheMutex());
    VerifiedFile &entry = cacheMap()[key];
    if (entry.size != size || entry.modified != modified)
        entry = VerifiedFile{};
    entry.size = size;
    entry.modified = modified;
    fill(entry);
}

/** @brief 文件未变时复用已算过的 SHA-256，否则重新计算并缓存。 */
QString fileDigestCached(const QString &path)
{
    qint64 size = -1;
    QDateTime modified;
    if (!fileStamp(path, &size, &modified))
        return {};
    const QString key = QFileInfo(path).absoluteFilePath();
    VerifiedFile entry;
    if (lookup(key, size, modified, &entry) && !entry.digest.isEmpty())
        return entry.digest;
    const QString digest = fileDigest(path);
    if (!digest.isEmpty())
        remember(key, size, modified, [digest](VerifiedFile &item) { item.digest = digest; });
    return digest;
}

/**
 * @brief 读取时的结构校验入口：文件未变则跳过完整性、外键等全文件检查。
 *
 * 归档在登记、备份和重新定位时都做过完整校验。同一进程内再次打开同一文件时，
 * 只要大小和修改时间没变，就不必每次重新扫描整个文件。
 */
bool verifyCached(const QString &path, ArchiveInfo *info, QString *error)
{
    qint64 size = -1;
    QDateTime modified;
    if (!fileStamp(path, &size, &modified))
        return fail(error, QStringLiteral("归档文件不存在"));
    const QString key = QFileInfo(path).absoluteFilePath();
    VerifiedFile entry;
    if (lookup(key, size, modified, &entry) && entry.verified) {
        if (info)
            *info = entry.info;
        return true;
    }
    ArchiveInfo fresh;
    if (!ArchiveService::verify(path, &fresh, error))
        return false;
    remember(key, size, modified,
             [&fresh](VerifiedFile &item) { item.info = fresh; item.verified = true; });
    if (info)
        *info = fresh;
    return true;
}

bool execute(QSqlDatabase db, const QString &sql, const QVariantList &values, QString *error)
{
    QSqlQuery query(db);
    if (!query.prepare(sql))
        return fail(error, query.lastError().text());
    for (const auto &value : values) query.addBindValue(value);
    return query.exec() || fail(error, query.lastError().text());
}

// 所有句柄和查询先析构，随后移除命名连接。
class ConnectionCleanup
{
public:
    explicit ConnectionCleanup(QString name) : m_name(std::move(name)) {}
    ~ConnectionCleanup() { QSqlDatabase::removeDatabase(m_name); }
private:
    QString m_name;
};

bool terminalBatch(Database &db, const QString &batch, QString *error)
{
    auto query = db.prepare(QStringLiteral(
        "SELECT status,(SELECT COUNT(*) FROM sub_task WHERE calib_task_id=?),"
        "(SELECT COUNT(*) FROM sub_task WHERE calib_task_id=?"
        " AND COALESCE(result,'') NOT IN ('PASS','FAIL','ABORTED'))"
        " FROM calib_task WHERE calib_task_id=?"));
    query.addBindValue(batch);
    query.addBindValue(batch);
    query.addBindValue(batch);
    if (!query.exec() || !query.next())
        return fail(error, QStringLiteral("归档批次不存在"));
    const QString status = query.value(0).toString();
    if ((status != QStringLiteral("COMPLETED") && status != QStringLiteral("ABORTED"))
        || query.value(1).toInt() == 0 || query.value(2).toInt() != 0)
        return fail(error, QStringLiteral("仅允许归档全部子任务已结束的完整批次"));
    return true;
}

bool build(const QString &sourcePath, const QString &batch, const QString &partial,
           QString *error)
{
    const QString name = connectionName();
    ConnectionCleanup cleanup(name);
    auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
    db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_URI;QSQLITE_BUSY_TIMEOUT=5000"));
    db.setDatabaseName(partial);
    if (!db.open()) return fail(error, db.lastError().text());
    const QString sourceUri = QUrl::fromLocalFile(QFileInfo(sourcePath).absoluteFilePath())
                                  .toString(QUrl::FullyEncoded) + QStringLiteral("?mode=ro");
    if (!execute(db, QStringLiteral("ATTACH DATABASE ? AS origin"), {sourceUri}, error))
        return false;
    if (!db.transaction()) return fail(error, db.lastError().text());
    // 首次读取源库即固定源快照。整个复制过程仅向新归档文件写入。
    const QStringList tables{QStringLiteral("relay_template"), QStringLiteral("template_item"),
        QStringLiteral("template_item_link"), QStringLiteral("test_case"),
        QStringLiteral("calib_task"), QStringLiteral("sub_task"),
        QStringLiteral("sub_task_metric_rule"), QStringLiteral("measure_record")};
    for (const auto &table : tables) {
        QSqlQuery schema(db);
        schema.prepare(QStringLiteral("SELECT sql FROM origin.sqlite_master WHERE type='table' AND name=?"));
        schema.addBindValue(table);
        if (!schema.exec() || !schema.next()
            || !execute(db, schema.value(0).toString(), {}, error)) {
            db.rollback();
            return fail(error, QStringLiteral("归档结构复制失败：%1").arg(table));
        }
        QString predicate;
        QVariantList values;
        if (table == QStringLiteral("calib_task")) {
            predicate = QStringLiteral(" WHERE calib_task_id=?");
            values = {batch};
        } else if (table == QStringLiteral("sub_task")) {
            predicate = QStringLiteral(" WHERE calib_task_id=?");
            values = {batch};
        } else if (table == QStringLiteral("sub_task_metric_rule")
                   || table == QStringLiteral("measure_record")) {
            predicate = QStringLiteral(" WHERE sub_task_id IN"
                " (SELECT sub_task_id FROM origin.sub_task WHERE calib_task_id=?)");
            values = {batch};
        }
        if (!execute(db, QStringLiteral("INSERT INTO main.%1 SELECT * FROM origin.%1").arg(table)
                     + predicate, values, error)) {
            db.rollback();
            return false;
        }
    }
    const QStringList finish{
        QStringLiteral("CREATE INDEX archive_records ON measure_record(sub_task_id,cycle_no,measure_record_id)"),
        QStringLiteral("CREATE INDEX archive_rules ON sub_task_metric_rule(sub_task_id)"),
        QStringLiteral("CREATE TABLE archive_manifest"
            "(format_version INTEGER NOT NULL,batch_id TEXT NOT NULL,sub_task_count INTEGER NOT NULL,"
            "record_count INTEGER NOT NULL,rule_count INTEGER NOT NULL,created_at TEXT NOT NULL)"),
        QStringLiteral("PRAGMA user_version=6")
    };
    for (const auto &sql : finish) {
        if (!execute(db, sql, {}, error)) {
            db.rollback();
            return false;
        }
    }
    if (!execute(db, QStringLiteral(
        "INSERT INTO archive_manifest SELECT 1,calib_task_id,"
        "(SELECT COUNT(*) FROM origin.sub_task WHERE calib_task_id=?),"
        "(SELECT COUNT(*) FROM origin.measure_record WHERE sub_task_id IN"
        " (SELECT sub_task_id FROM origin.sub_task WHERE calib_task_id=?)),"
        "(SELECT COUNT(*) FROM origin.sub_task_metric_rule WHERE sub_task_id IN"
        " (SELECT sub_task_id FROM origin.sub_task WHERE calib_task_id=?)),"
        "strftime('%Y-%m-%dT%H:%M:%fZ','now') FROM origin.calib_task WHERE calib_task_id=?"),
        {batch, batch, batch, batch}, error)) {
        db.rollback();
        return false;
    }
    if (!db.commit()) return fail(error, db.lastError().text());
    return true;
}
}

bool ArchiveService::verify(const QString &path, ArchiveInfo *info, QString *error)
{
    if (!QFileInfo(path).isFile()) return fail(error, QStringLiteral("归档文件不存在"));
    Database db(connectionName());
    if (!db.openReadOnly(path)) return fail(error, db.lastError());
    auto tables = db.exec(QStringLiteral(
        "SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND name IN"
        " ('relay_template','template_item','template_item_link','test_case','calib_task',"
        "'sub_task','sub_task_metric_rule','measure_record','archive_manifest')"));
    if (!tables.next() || tables.value(0).toInt() != 9)
        return fail(error, QStringLiteral("归档缺少必要数据表"));
    auto version = db.exec(QStringLiteral("PRAGMA user_version"));
    if (!version.next() || version.value(0).toInt() != 6)
        return fail(error, QStringLiteral("不支持的归档结构版本"));
    auto check = db.exec(QStringLiteral("PRAGMA integrity_check"));
    if (check.lastError().isValid() || !check.next()
        || check.value(0).toString() != QStringLiteral("ok") || check.next())
        return fail(error, QStringLiteral("归档完整性检查失败"));
    auto foreign = db.exec(QStringLiteral("PRAGMA foreign_key_check"));
    if (foreign.lastError().isValid() || foreign.next())
        return fail(error, QStringLiteral("归档外键检查失败"));
    auto manifest = db.exec(QStringLiteral("SELECT format_version,batch_id,sub_task_count,record_count,rule_count"
                                          " FROM archive_manifest"));
    if (manifest.lastError().isValid() || !manifest.next() || manifest.value(0).toInt() != 1)
        return fail(error, QStringLiteral("归档清单无效"));
    ArchiveInfo result;
    result.batchId = manifest.value(1).toString();
    const int expectedTasks = manifest.value(2).toInt();
    result.recordCount = manifest.value(3).toLongLong();
    const qint64 expectedRules = manifest.value(4).toLongLong();
    if (manifest.next()) return fail(error, QStringLiteral("归档清单重复"));
    if (!terminalBatch(db, result.batchId, error)) return false;
    auto batches = db.exec(QStringLiteral("SELECT COUNT(*) FROM calib_task"));
    auto count = db.exec(QStringLiteral("SELECT COUNT(*) FROM measure_record"));
    auto rules = db.exec(QStringLiteral("SELECT COUNT(*) FROM sub_task_metric_rule"));
    auto tasks = db.exec(QStringLiteral("SELECT sub_task_id FROM sub_task ORDER BY sub_task_id"));
    if (tasks.lastError().isValid()) return fail(error, tasks.lastError().text());
    while (tasks.next()) result.subTaskIds.append(tasks.value(0).toString());
    if (!batches.next() || batches.value(0).toInt() != 1 || !count.next()
        || count.value(0).toLongLong() != result.recordCount
        || !rules.next() || rules.value(0).toLongLong() != expectedRules
        || result.subTaskIds.size() != expectedTasks)
        return fail(error, QStringLiteral("归档清单与实际数据不一致"));
    if (info) *info = result;
    return true;
}

bool ArchiveService::create(const QString &sourcePath, const QString &batchId,
                            const QString &destination, QString *error)
{
    if (batchId.isEmpty() || !QFileInfo(sourcePath).isFile() || destination.isEmpty())
        return fail(error, QStringLiteral("源库、批次或归档路径无效"));
    const QString target = QFileInfo(destination).absoluteFilePath();
    const QString sourceCanonical = QFileInfo(sourcePath).canonicalFilePath();
    if (sourceCanonical == QFileInfo(target).canonicalFilePath()
        || sourceCanonical == QFileInfo(target + QStringLiteral(".partial")).canonicalFilePath())
        return fail(error, QStringLiteral("归档路径不能覆盖源库"));
    if (!QDir().mkpath(QFileInfo(target).absolutePath()))
        return fail(error, QStringLiteral("无法创建归档目录"));
    QLockFile lock(target + QStringLiteral(".lock"));
    if (!lock.tryLock(0)) return fail(error, QStringLiteral("此归档正在生成"));
    ArchiveInfo info;
    if (QFileInfo::exists(target)) {
        if (!verify(target, &info, error)) return false;
        return info.batchId == batchId || fail(error, QStringLiteral("目标文件属于其他批次"));
    }
    const QString partial = target + QStringLiteral(".partial");
    if (QFileInfo::exists(partial)) {
        if (verify(partial, &info, nullptr) && info.batchId == batchId)
            return QFile::rename(partial, target) || fail(error, QStringLiteral("无法封存已有归档"));
        if (!QFile::remove(partial)) return fail(error, QStringLiteral("无法清理未完成归档"));
    }
    // 先验证主库终态，复制后再从归档快照验证终态，覆盖并发状态变化。
    {
        Database source(connectionName());
        if (!source.openReadOnly(sourcePath)) return fail(error, source.lastError());
        auto location = source.prepare(QStringLiteral("SELECT 1 FROM archive_batch WHERE batch_id=?"));
        location.addBindValue(batchId);
        if (!location.exec()) return fail(error, location.lastError().text());
        if (location.next())
            return fail(error, QStringLiteral("此批次明细已归档，请使用已登记的归档文件"));
        auto version = source.exec(QStringLiteral("PRAGMA user_version"));
        if (!version.next() || version.value(0).toInt() != 6)
            return fail(error, QStringLiteral("源库结构版本不受支持"));
        if (!terminalBatch(source, batchId, error)) return false;
    }
    if (!build(sourcePath, batchId, partial, error) || !verify(partial, &info, error)) {
        QFile::remove(partial);
        return false;
    }
    if (!QFile::rename(partial, target))
        return fail(error, QStringLiteral("无法封存归档，可重试恢复"));
    return true;
}

bool ArchiveService::verifyForRead(const QString &path, ArchiveInfo *info, QString *error)
{
    return verifyCached(path, info, error);
}

bool ArchiveService::load(const QString &path, const QString &subTaskId,
                          TaskMetricSnapshot *snapshot, QString *error)
{
    ArchiveInfo info;
    if (!verifyForRead(path, &info, error)) return false;
    if (!info.subTaskIds.contains(subTaskId))
        return fail(error, QStringLiteral("归档中没有指定报告"));
    Database db(connectionName());
    if (!db.openReadOnly(path)) return fail(error, db.lastError());
    return TaskMetricService().load(subTaskId, snapshot, error, &db);
}

bool ArchiveService::resolve(const QString &subTaskId, QString *archivePath, QString *error,
                             Database *source)
{
    if (!archivePath) return fail(error, QStringLiteral("归档路径输出为空"));
    auto query = (source ? source : Database::instance())->prepare(QStringLiteral(
        "SELECT a.archive_path,a.sha256 FROM archive_batch a"
        " JOIN sub_task st ON st.calib_task_id=a.batch_id WHERE st.sub_task_id=?"));
    query.addBindValue(subTaskId);
    if (!query.exec()) return fail(error, query.lastError().text());
    archivePath->clear();
    if (!query.next()) return true;
    const QString path = query.value(0).toString();
    const QString digest = fileDigestCached(path);
    if (digest.isEmpty() || digest != query.value(1).toString())
        return fail(error, QStringLiteral("归档文件缺失、不可读或校验值不一致：%1").arg(path));
    *archivePath = path;
    return true;
}

QString ArchiveService::registeredPath(const QString &batchId)
{
    auto query = Database::instance()->prepare(
        QStringLiteral("SELECT archive_path FROM archive_batch WHERE batch_id=?"));
    query.addBindValue(batchId);
    return query.exec() && query.next() ? query.value(0).toString() : QString();
}

QString ArchiveService::nextCandidate(int retainDays, QString *error)
{
    auto busy = Database::instance()->exec(QStringLiteral(
        "SELECT 1 FROM calib_task WHERE status IN ('PENDING','RUNNING')"
        " UNION ALL SELECT 1 FROM sub_task WHERE result='PENDING' LIMIT 1"));
    if (busy.lastError().isValid()) {
        fail(error, busy.lastError().text());
        return {};
    }
    if (busy.next()) return {};
    auto query = Database::instance()->prepare(QStringLiteral(
        "SELECT ct.calib_task_id FROM calib_task ct"
        " WHERE ct.status IN ('COMPLETED','ABORTED')"
        " AND datetime(COALESCE(ct.end_time,ct.created_at)) < datetime('now',?)"
        " AND NOT EXISTS(SELECT 1 FROM archive_batch a WHERE a.batch_id=ct.calib_task_id)"
        " AND EXISTS(SELECT 1 FROM sub_task st WHERE st.calib_task_id=ct.calib_task_id)"
        " AND NOT EXISTS(SELECT 1 FROM sub_task st WHERE st.calib_task_id=ct.calib_task_id"
        " AND COALESCE(st.result,'') NOT IN ('PASS','FAIL','ABORTED'))"
        " ORDER BY ct.created_at,ct.calib_task_id LIMIT 1"));
    query.addBindValue(QStringLiteral("-%1 days").arg(qMax(0, retainDays)));
    if (!query.exec()) {
        fail(error, query.lastError().text());
        return {};
    }
    return query.next() ? query.value(0).toString() : QString();
}

bool ArchiveService::backup(const QString &source, const QString &destination, QString *error)
{
    if (!verify(source, nullptr, error)) return false;
    const QString target = QFileInfo(destination).absoluteFilePath();
    if (QFileInfo(source).canonicalFilePath() == QFileInfo(target).canonicalFilePath())
        return fail(error, QStringLiteral("备份位置必须与归档不同"));
    const QString digest = fileDigest(source);
    if (QFileInfo::exists(target))
        return fileDigest(target) == digest || fail(error, QStringLiteral("备份目标已存在且内容不同"));
    if (!QDir().mkpath(QFileInfo(target).absolutePath()))
        return fail(error, QStringLiteral("无法创建备份目录"));
    QLockFile lock(target + QStringLiteral(".lock"));
    if (!lock.tryLock(0)) return fail(error, QStringLiteral("备份正在生成"));
    if (QFileInfo::exists(target))
        return fileDigest(target) == digest || fail(error, QStringLiteral("备份目标已存在且内容不同"));
    QFile input(source);
    QSaveFile output(target);
    if (!input.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly))
        return fail(error, QStringLiteral("无法打开归档或备份目标"));
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!input.atEnd()) {
        const QByteArray chunk = input.read(1024 * 1024);
        if (chunk.isEmpty() && input.error() != QFile::NoError)
            return fail(error, input.errorString());
        hash.addData(chunk);
        if (output.write(chunk) != chunk.size())
            return fail(error, output.errorString());
    }
    if (QString::fromLatin1(hash.result().toHex()) != digest)
        return fail(error, QStringLiteral("备份期间源归档发生变化"));
    return output.commit() || fail(error, output.errorString());
}

bool ArchiveService::relink(const QString &batchId, const QString &path, QString *error,
                            Database *source)
{
    ArchiveInfo info;
    if (!verify(path, &info, error)) return false;
    if (info.batchId != batchId) return fail(error, QStringLiteral("归档批次不匹配"));
    const QString digest = fileDigest(path);
    auto update = (source ? source : Database::instance())->prepare(QStringLiteral(
        "UPDATE archive_batch SET archive_path=? WHERE batch_id=? AND sha256=?"));
    update.addBindValue(QFileInfo(path).canonicalFilePath());
    update.addBindValue(batchId);
    update.addBindValue(digest);
    if (!update.exec() || update.numRowsAffected() != 1)
        return fail(error, QStringLiteral("文件与原归档校验值不一致"));
    return true;
}

bool ArchiveService::relocate(const QString &sourcePath, const QString &batchId,
                              const QString &archivePath, QString *error)
{
    ArchiveInfo info;
    if (!verify(archivePath, &info, error)) return false;
    if (info.batchId != batchId) return fail(error, QStringLiteral("归档批次不匹配"));
    const QString canonical = QFileInfo(archivePath).canonicalFilePath();
    if (canonical == QFileInfo(sourcePath).canonicalFilePath())
        return fail(error, QStringLiteral("归档文件不能是主库"));
    QLockFile fileLock(canonical + QStringLiteral(".lock"));
    if (!fileLock.tryLock(0)) return fail(error, QStringLiteral("归档文件正在使用"));
    const QString digest = fileDigest(canonical);
    if (digest.isEmpty()) return fail(error, QStringLiteral("无法读取归档校验值"));
    const QString name = connectionName();
    ConnectionCleanup cleanup(name);
    auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
    db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_URI;QSQLITE_BUSY_TIMEOUT=5000"));
    db.setDatabaseName(sourcePath);
    if (!db.open()) return fail(error, db.lastError().text());
    const QString uri = QUrl::fromLocalFile(canonical).toString(QUrl::FullyEncoded)
        + QStringLiteral("?mode=ro");
    if (!execute(db, QStringLiteral("PRAGMA foreign_keys=ON"), {}, error)
        || !execute(db, QStringLiteral("ATTACH DATABASE ? AS sealed"), {uri}, error)
        || !execute(db, QStringLiteral("BEGIN IMMEDIATE"), {}, error)) return false;
    // 主库位置登记与明细删除共享一个事务，退出或失败时一起回滚。
    QSqlQuery previous(db);
    previous.prepare(QStringLiteral("SELECT archive_path,sha256 FROM archive_batch WHERE batch_id=?"));
    previous.addBindValue(batchId);
    if (!previous.exec()) {
        db.rollback();
        return fail(error, previous.lastError().text());
    }
    if (previous.next()) {
        const bool same = previous.value(0).toString() == canonical
            && previous.value(1).toString() == digest;
        db.rollback();
        return same || fail(error, QStringLiteral("批次已指向其他归档，请先核对位置"));
    }
    QSqlQuery active(db);
    if (!active.exec(QStringLiteral(
        "SELECT 1 FROM calib_task WHERE status IN ('PENDING','RUNNING')"
        " UNION ALL SELECT 1 FROM sub_task WHERE result='PENDING' LIMIT 1"))
        || active.next()) {
        db.rollback();
        return fail(error, QStringLiteral("存在运行或待启动试验，请结束后再清理主库明细"));
    }
    for (const QString &table : {QStringLiteral("calib_task"), QStringLiteral("sub_task"),
                                QStringLiteral("sub_task_metric_rule"), QStringLiteral("measure_record")}) {
        const bool detail = table == QStringLiteral("sub_task_metric_rule") || table == QStringLiteral("measure_record");
        const QString filter = detail
            ? QStringLiteral(" WHERE sub_task_id IN (SELECT sub_task_id FROM main.sub_task WHERE calib_task_id=?)")
            : QStringLiteral(" WHERE calib_task_id=?");
        const QString live = QStringLiteral("SELECT * FROM main.%1").arg(table) + filter;
        const QString sealed = QStringLiteral("SELECT * FROM sealed.%1").arg(table);
        for (const bool reverse : {false, true}) {
            QSqlQuery difference(db);
            difference.prepare(QStringLiteral("SELECT 1 FROM (")
                + (reverse ? sealed : live) + QStringLiteral(" EXCEPT ")
                + (reverse ? live : sealed) + QStringLiteral(") LIMIT 1"));
            difference.addBindValue(batchId);
            if (!difference.exec() || difference.next()) {
                db.rollback();
                return fail(error, QStringLiteral("主库与归档内容不一致，保留主库明细：%1").arg(table));
            }
        }
    }
    if (fileDigest(canonical) != digest) {
        db.rollback();
        return fail(error, QStringLiteral("归档文件在校验期间发生变化"));
    }
    for (const QString &table : {QStringLiteral("measure_record"), QStringLiteral("sub_task_metric_rule")}) {
        for (const QString &operation : {QStringLiteral("INSERT"), QStringLiteral("UPDATE")}) {
            const QString sql = QStringLiteral(
                "CREATE TRIGGER IF NOT EXISTS archive_guard_%1_%2 BEFORE %2 ON %1"
                " WHEN EXISTS (SELECT 1 FROM archive_batch a JOIN sub_task st"
                " ON st.calib_task_id=a.batch_id WHERE st.sub_task_id=NEW.sub_task_id)"
                " BEGIN SELECT RAISE(ABORT,'archived detail is read-only'); END").arg(table, operation);
            if (!execute(db, sql, {}, error)) {
                db.rollback();
                return false;
            }
        }
    }
    if (!execute(db, QStringLiteral(
        "INSERT INTO archive_batch(batch_id,archive_path,sha256,record_count) VALUES(?,?,?,?)"),
        {batchId, canonical, digest, info.recordCount}, error)
        || !execute(db, QStringLiteral("DELETE FROM measure_record WHERE sub_task_id IN"
            " (SELECT sub_task_id FROM sub_task WHERE calib_task_id=?)"), {batchId}, error)
        || !execute(db, QStringLiteral("DELETE FROM sub_task_metric_rule WHERE sub_task_id IN"
            " (SELECT sub_task_id FROM sub_task WHERE calib_task_id=?)"), {batchId}, error)) {
        db.rollback();
        return false;
    }
    if (!db.commit()) {
        db.rollback();
        return fail(error, db.lastError().text());
    }
    return true;
}
