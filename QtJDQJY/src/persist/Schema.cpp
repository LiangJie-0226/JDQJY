/**
 * @file Schema.cpp
 * @brief 数据库结构初始化实现。
 *
 * DDL 维护在 db/schema.sql（嵌入资源 :/db/schema.sql）。
 * 种子数据维护在 db/seed.sql（嵌入资源 :/db/seed.sql）。
 * 开发阶段不维护旧结构升级脚本：发现数据库结构不兼容时，直接删除开发库，
 * 再由当前 schema.sql 与 seed.sql 完整重建。
 */
#include "Schema.h"
#include "Database.h"
#include "TransactionGuard.h"
#include "util/Logger.h"
#include <QCryptographicHash>
#include <QFile>
#include <QSqlError>
#include <QSqlQuery>

namespace {

constexpr int kCurrentSchemaVersion = 6;

bool executeChecked(Database *db, const QString &sql, QString *error)
{
    QSqlQuery query = db->exec(sql);
    if (!query.lastError().isValid())
        return true;
    if (error) {
        *error = QStringLiteral("SQL执行失败：%1\nSQL：%2")
                     .arg(query.lastError().text(), sql);
    }
    return false;
}

bool tableExists(Database *db, const QString &tableName, QString *error)
{
    QSqlQuery query = db->prepare(
        QStringLiteral("SELECT 1 FROM sqlite_master WHERE type='table' AND name=?"));
    query.addBindValue(tableName);
    if (!query.exec()) {
        if (error)
            *error = query.lastError().text();
        return false;
    }
    return query.next();
}

bool columnExists(Database *db,
                  const QString &tableName,
                  const QString &columnName,
                  QString *error)
{
    QSqlQuery query = db->exec(
        QStringLiteral("PRAGMA table_info(%1)").arg(tableName));
    if (query.lastError().isValid()) {
        if (error)
            *error = query.lastError().text();
        return false;
    }
    while (query.next()) {
        if (query.value(1).toString() == columnName)
            return true;
    }
    return false;
}

int schemaVersion(Database *db, QString *error)
{
    QSqlQuery query = db->exec(QStringLiteral("PRAGMA user_version"));
    if (query.lastError().isValid() || !query.next()) {
        if (error) {
            *error = query.lastError().isValid()
                ? query.lastError().text()
                : QStringLiteral("无法读取 PRAGMA user_version");
        }
        return -1;
    }
    return query.value(0).toInt();
}

QString currentDatabaseSignature()
{
    QCryptographicHash hash(QCryptographicHash::Sha256);
    const QStringList resources {
        QStringLiteral(":/db/schema.sql"),
        QStringLiteral(":/db/seed.sql")
    };
    for (const QString &resource : resources) {
        QFile file(resource);
        if (!file.open(QIODevice::ReadOnly))
            return {};
        hash.addData(file.readAll());
        hash.addData("\n--RESOURCE--\n");
    }
    return QString::fromLatin1(hash.result().toHex());
}

QString storedDatabaseSignature(Database *db)
{
    QSqlQuery query = db->exec(
        QStringLiteral("SELECT signature FROM dev_schema_meta WHERE id=1"));
    return query.next() ? query.value(0).toString() : QString();
}

} // namespace

/** @brief 从 Qt 资源文件加载 SQL 脚本：先去除 -- 注释，再按分号切分为独立语句。 */
static QStringList loadSqlResource(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};

    const QString content = QString::fromUtf8(f.readAll());
    QStringList result;

    // 1) 先按行去除注释（包括整行注释和行尾 -- 注释），再拼成无注释的内容
    QString cleaned;
    cleaned.reserve(content.size());
    for (const QString &line : content.split('\n')) {
        QString l = line;
        // 去掉行尾 -- 注释（不考虑字符串内的 -- ，schema.sql/seed.sql 中无此场景）
        const int idx = l.indexOf("--");
        if (idx >= 0)
            l = l.left(idx);
        const QString trimmed = l.trimmed();
        if (!trimmed.isEmpty())
            cleaned += trimmed + ' ';
    }

    // 2) 按分号切分为独立语句
    for (const QString &raw : cleaned.split(';', Qt::SkipEmptyParts)) {
        const QString stmt = raw.trimmed();
        if (!stmt.isEmpty())
            result << stmt;
    }
    return result;
}

/**
 * @brief 获取所有建表 DDL 语句（从嵌入资源 :/db/schema.sql 加载）。
 * @return SQL 语句字符串列表。
 */
QStringList Schema::createStatements()
{
    return loadSqlResource(":/db/schema.sql");
}

/**
 * @brief 获取所有种子数据 SQL 语句（从嵌入资源 :/db/seed.sql 加载）。
 * @return SQL 语句字符串列表。
 */
QStringList Schema::seedStatements()
{
    return loadSqlResource(":/db/seed.sql");
}

/**
 * @brief 打开数据库并保证当前开发结构就绪。
 *
 * 空数据库直接建表；已有数据库若版本或关键结构与当前代码不一致，则删除该
 * 开发数据库及其 WAL/SHM 辅助文件，并按当前 SQL 资源重建，不迁移旧数据。
 *
 * @param dbPath 数据库文件完整路径。
 * @param error  输出参数，出错时填入错误信息（可为 nullptr）。
 * @return 全部初始化成功返回 true。
 */
bool Schema::ensureInitialized(const QString &dbPath, QString *error)
{
    auto *db = Database::instance();
    if (!db->open(dbPath)) {
        if (error) *error = db->lastError();
        return false;
    }

    const int storedMarker = schemaVersion(db, error);
    if (storedMarker < 0) {
        return false;
    }

    const QString currentSignature = currentDatabaseSignature();
    if (currentSignature.isEmpty()) {
        if (error)
            *error = QStringLiteral("无法读取当前数据库SQL资源，不能初始化开发库");
        return false;
    }

    const bool hasApplicationSchema =
        tableExists(db, QStringLiteral("sub_task"), error)
        || tableExists(db, QStringLiteral("relay_template"), error);
    const QString storedSignature = hasApplicationSchema
        && tableExists(db, QStringLiteral("dev_schema_meta"), error)
        ? storedDatabaseSignature(db) : QString{};
    // 兼容仅更新种子前的资源签名，以保留已有案例和试验记录。
    const QStringList previousSeedSignatures {
        QStringLiteral("cdc80d14242df2572bdff23a3baa69504f10cf3368d541f0bc71aa98e69cfea4"),
        QStringLiteral("3b690d3e1508096351abe11a7b924e4be4c61ffa4bde567cccc1d07a7baf3dcf"),
        QStringLiteral("bb52d0d299304213f5e9c36f04cf0a79bbd07f89c3cd4e43727b582877261f03"),
        QStringLiteral("13c8c25d3ccab256474a932e0e49747c289aa642dc891e76310cba952f8a42c8"),
        QStringLiteral("2c0d760b9b59a64cac0108b267cda437497edba16dab86a73c0b6f6bc9061a9b"),
        QStringLiteral("1f0ba486489fca724caab8c947a6ae1adaabd9acfd004e68c18debe2c42a03d0"),
        QStringLiteral("39e601d8055fb0e51cdacd658278b4236c96b0ed04ac1d05346f9427e7697f2f"),
        QStringLiteral("dabb9ea570949ae5e22942a5fb5e40360a868c4364d4ba90b8f6b30ff7128781"),
        QStringLiteral("5ce6dfddf1fd9ae096d2e2c211e88214290be769742a965b605caed175242bf4"),
        QStringLiteral("a1e89dd6e3e05c7705e97dee0e987aec03af5ea461c7da8cfa4acb8336344d58"),
        QStringLiteral("63b7dcc23fce29826ffd8ac31fb0930759d261f2c6a45bf73927ad5da129a8f3"),
        QStringLiteral("0f0e33a4ae0f5e100ce947eeb6170982524b84d202b639f5add4b3586619550a")
    };
    const bool currentStructure = hasApplicationSchema
        && (storedSignature == currentSignature
            || previousSeedSignatures.contains(storedSignature))
        && tableExists(db, QStringLiteral("sub_task_metric_rule"), error)
        && columnExists(db, QStringLiteral("sub_task"),
                        QStringLiteral("report_no"), error)
        && columnExists(db, QStringLiteral("sub_task"),
                        QStringLiteral("relay_template_id"), error)
        && columnExists(db, QStringLiteral("sub_task"),
                        QStringLiteral("planned_cycle_count"), error);

    bool rebuilt = false;
    if (hasApplicationSchema && !currentStructure) {
        if (dbPath.trimmed().isEmpty()) {
            if (error)
                *error = QStringLiteral("开发库结构不兼容，但数据库路径为空，无法重建");
            return false;
        }
        db->close();
        const QStringList filesToRemove {
            dbPath,
            dbPath + QStringLiteral("-wal"),
            dbPath + QStringLiteral("-shm")
        };
        for (const QString &path : filesToRemove) {
            if (QFile::exists(path) && !QFile::remove(path)) {
                if (error)
                    *error = QStringLiteral("无法覆盖开发数据库文件：%1").arg(path);
                return false;
            }
        }
        if (!db->open(dbPath)) {
            if (error)
                *error = db->lastError();
            return false;
        }
        rebuilt = true;
    }

    TransactionGuard transaction(db);
    if (!transaction) {
        if (error)
            *error = db->lastError();
        return false;
    }

    for (const QString &sql : createStatements()) {
        if (!executeChecked(db, sql, error)) {
            transaction.rollback();
            return false;
        }
    }

    // Recovery metadata is additive and versioned independently of the archive format.
    // Do not change the SQL-resource signature: doing so would rebuild existing development databases.
    const QStringList recoveryDdl {
        QStringLiteral("CREATE TABLE IF NOT EXISTS task_execution_snapshot (sub_task_id TEXT PRIMARY KEY NOT NULL REFERENCES sub_task(sub_task_id) ON DELETE CASCADE, profile BLOB NOT NULL, completed_rounds INTEGER NOT NULL DEFAULT 0 CHECK(completed_rounds>=0))"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS task_daily_sequence (day TEXT PRIMARY KEY, last_number INTEGER NOT NULL CHECK(last_number>0))"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS task_resume_offset (sub_task_id TEXT PRIMARY KEY REFERENCES sub_task(sub_task_id) ON DELETE CASCADE, rounds INTEGER NOT NULL CHECK(rounds>=0))"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS measurement_recovery_meta (id INTEGER PRIMARY KEY CHECK(id=1),format_version INTEGER NOT NULL,database_uuid TEXT NOT NULL)"),
        QStringLiteral("INSERT OR IGNORE INTO measurement_recovery_meta VALUES(1,1,lower(hex(randomblob(16))))"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS measurement_ingest_checkpoint (journal_id TEXT PRIMARY KEY NOT NULL,last_sequence INTEGER NOT NULL CHECK(last_sequence>=0))")
    };
    for (const auto &sql : recoveryDdl) {
        if (!executeChecked(db, sql, error)) return false;
    }
    // 已有同版本数据库不得重放种子清理脚本；它会重建规则主键并破坏运行快照。
    const QStringList seeds = currentStructure ? QStringList{} : seedStatements();
    for (const QString &sql : seeds) {
        if (!executeChecked(db, sql, error)) {
            transaction.rollback();
            return false;
        }
    }

    if (!executeChecked(
            db,
            QStringLiteral(
                "INSERT INTO dev_schema_meta(id,signature) VALUES(1,'%1') "
                "ON CONFLICT(id) DO UPDATE SET signature=excluded.signature")
                .arg(currentSignature),
            error)) {
        transaction.rollback();
        return false;
    }

    if (!executeChecked(
            db,
            QStringLiteral("PRAGMA user_version=%1").arg(kCurrentSchemaVersion),
            error)) {
        transaction.rollback();
        return false;
    }
    if (!transaction.commit()) {
        if (error)
            *error = db->lastError();
        return false;
    }

    Logger::info("Schema", rebuilt
        ? QStringLiteral("检测到开发库结构变化，已覆盖重建当前数据库")
        : QStringLiteral("数据库当前结构初始化完成（标识=%1）")
              .arg(kCurrentSchemaVersion));
    return true;
}
