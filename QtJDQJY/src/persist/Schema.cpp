/**
 * @file Schema.cpp
 * @brief 数据库结构定义与迁移实现。
 *
 * DDL 维护在 db/schema.sql（嵌入资源 :/db/schema.sql）。
 * 种子数据维护在 db/seed.sql（嵌入资源 :/db/seed.sql）。
 * 修改表结构/种子数据优先编辑对应 SQL 文件；所有建表语句使用 IF NOT EXISTS。
 * 对已有数据库无法由 IF NOT EXISTS 覆盖的列变更，由本文件按照 user_version
 * 执行显式迁移，并在同一事务中完成建表、迁移和种子数据初始化。
 */
#include "Schema.h"
#include "Database.h"
#include "TransactionGuard.h"
#include "util/Logger.h"
#include <QFile>
#include <QPair>
#include <QSqlError>
#include <QSqlQuery>

namespace {

constexpr int kCurrentSchemaVersion = 5;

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
 * @brief 打开数据库并依次执行：旧结构迁移 → 幂等建表 → 种子数据插入。
 *
 * 迁移规则：
 *   ① system_config 缺少 editable 列          → ALTER TABLE 追加并保留原数据
 *   ② template_item 仍含 relay_template_id 列 → 备份旧表后重建不兼容关系表
 *   ③ sub_task / measure_record 新增 slot 列  → ALTER TABLE 幂等追加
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

    TransactionGuard transaction(db);
    if (!transaction) {
        if (error)
            *error = db->lastError();
        return false;
    }

    const int oldVersion = schemaVersion(db, error);
    if (oldVersion < 0) {
        transaction.rollback();
        return false;
    }

    // 旧配置表只追加 editable 列，保留用户已有配置值。
    if (tableExists(db, QStringLiteral("system_config"), error)
        && !columnExists(db, QStringLiteral("system_config"),
                         QStringLiteral("editable"), error)) {
        if (!executeChecked(
                db,
                QStringLiteral(
                    "ALTER TABLE system_config ADD COLUMN editable INTEGER DEFAULT 1"),
                error)) {
            transaction.rollback();
            return false;
        }
        Logger::info("Schema", "system_config 已追加 editable 列");
    }

    // 旧指标表与当前结构不兼容时，先生成可恢复备份，再重建关系表。
    if (tableExists(db, QStringLiteral("template_item"), error)
        && columnExists(db, QStringLiteral("template_item"),
                        QStringLiteral("relay_template_id"), error)) {
        const QStringList backupAndResetStatements {
            QStringLiteral("CREATE TABLE IF NOT EXISTS legacy_template_item_backup AS SELECT * FROM template_item"),
            QStringLiteral("CREATE TABLE IF NOT EXISTS legacy_relay_template_backup AS SELECT * FROM relay_template"),
            QStringLiteral("DROP TABLE IF EXISTS measure_record"),
            QStringLiteral("DROP TABLE IF EXISTS template_case_item_link"),
            QStringLiteral("DROP TABLE IF EXISTS template_case_link"),
            QStringLiteral("DROP TABLE IF EXISTS template_item_link"),
            QStringLiteral("DROP TABLE IF EXISTS template_item"),
            QStringLiteral("DROP TABLE IF EXISTS relay_template")
        };
        for (const QString &sql : backupAndResetStatements) {
            if (!executeChecked(db, sql, error)) {
                transaction.rollback();
                return false;
            }
        }
        Logger::info("Schema", "旧指标结构已备份到 legacy_*_backup 表后重建");
    }

    // V5：历史/报告页迁移到 calib_task / sub_task / measure_record。
    // 按产品决策直接重建数据库结构，不保留旧 test_session / test_result 数据。
    const QStringList legacySessionTables {
        QStringLiteral("test_result"),
        QStringLiteral("test_session")
    };
    for (const QString &table : legacySessionTables) {
        if (!tableExists(db, table, error))
            continue;
        if (!executeChecked(db,
                            QStringLiteral("DROP TABLE IF EXISTS %1").arg(table),
                            error)) {
            transaction.rollback();
            return false;
        }
        Logger::info("Schema",
                     QStringLiteral("旧历史表 %1 已直接删除（不备份）")
                         .arg(table));
    }

    for (const QString &sql : createStatements()) {
        if (!executeChecked(db, sql, error)) {
            transaction.rollback();
            return false;
        }
    }

    // 新数据库建表完成后，再对已有旧表追加槽位列。
    const QList<QPair<QString, QString>> slotMigrations {
        {QStringLiteral("sub_task"),
         QStringLiteral("ALTER TABLE sub_task ADD COLUMN slot INTEGER DEFAULT -1")},
        {QStringLiteral("measure_record"),
         QStringLiteral("ALTER TABLE measure_record ADD COLUMN slot INTEGER DEFAULT -1")}
    };
    for (const auto &migration : slotMigrations) {
        if (!columnExists(db, migration.first, QStringLiteral("slot"), error)) {
            if (!executeChecked(db, migration.second, error)) {
                transaction.rollback();
                return false;
            }
            Logger::info("Schema",
                         QStringLiteral("%1 已追加 slot 列").arg(migration.first));
        }
    }

    // V3：补充协议任务号以及异步指标结果关联字段。
    const QList<QPair<QString, QString>> resultMigrations {
        {QStringLiteral("sub_task.protocol_task_id"),
         QStringLiteral("ALTER TABLE sub_task ADD COLUMN protocol_task_id INTEGER DEFAULT 0")},
        {QStringLiteral("measure_record.item_bit"),
         QStringLiteral("ALTER TABLE measure_record ADD COLUMN item_bit INTEGER DEFAULT -1")},
        {QStringLiteral("measure_record.channel"),
         QStringLiteral("ALTER TABLE measure_record ADD COLUMN channel TEXT NOT NULL DEFAULT ''")},
        {QStringLiteral("measure_record.valid"),
         QStringLiteral("ALTER TABLE measure_record ADD COLUMN valid INTEGER DEFAULT 1")},
        {QStringLiteral("measure_record.timestamp_us"),
         QStringLiteral("ALTER TABLE measure_record ADD COLUMN timestamp_us INTEGER DEFAULT 0")},
        {QStringLiteral("measure_record.fault_flags"),
         QStringLiteral("ALTER TABLE measure_record ADD COLUMN fault_flags INTEGER DEFAULT 0")}
    };
    for (const auto &migration : resultMigrations) {
        const QStringList parts = migration.first.split(QLatin1Char('.'));
        if (parts.size() != 2)
            continue;
        if (!columnExists(db, parts.at(0), parts.at(1), error)) {
            if (!executeChecked(db, migration.second, error)) {
                transaction.rollback();
                return false;
            }
            Logger::info("Schema",
                         QStringLiteral("%1 已追加").arg(migration.first));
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

    Logger::info("Schema",
                 QStringLiteral("数据库结构版本 %1 -> %2，初始化完成")
                     .arg(oldVersion)
                     .arg(kCurrentSchemaVersion));
    return true;
}
