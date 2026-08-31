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
    const bool currentStructure = hasApplicationSchema
        && tableExists(db, QStringLiteral("dev_schema_meta"), error)
        && storedDatabaseSignature(db) == currentSignature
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

    for (const QString &sql : seedStatements()) {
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
