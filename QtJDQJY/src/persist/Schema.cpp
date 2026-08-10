#include "Schema.h"
#include "Database.h"
#include "util/Logger.h"
#include <QFile>

/**
 * @file Schema.cpp
 * @brief 数据库结构定义。
 *
 * DDL 维护在 db/schema.sql（嵌入资源 :/db/schema.sql）。
 * 种子数据维护在 db/seed.sql（嵌入资源 :/db/seed.sql）。
 * 修改表结构/种子数据只需编辑对应 SQL 文件；所有建表语句使用 IF NOT EXISTS，
 * 程序启动时幂等执行，无版本迁移逻辑。
 */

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

QStringList Schema::createStatements()
{
    return loadSqlResource(":/db/schema.sql");
}

QStringList Schema::seedStatements()
{
    return loadSqlResource(":/db/seed.sql");
}

// 旧结构迁移说明（DROP 的表均由下方 create/seed 重建，内容均为种子数据，可安全重建）：
//   ① system_config 缺少 editable 列        → 旧配置表，删表重建
//   ② template_item 仍含 relay_template_id 列 → 旧指标结构，删关联 4 表重建
/** @brief 打开数据库并按顺序执行：旧结构迁移 → 幂等建表 → 种子数据插入。 */
bool Schema::ensureInitialized(const QString &dbPath, QString *error)
{
    auto *db = Database::instance();
    if (!db->open(dbPath)) {
        if (error) *error = db->lastError();
        return false;
    }

    // 迁移①：system_config 旧结构（无 editable 列）
    auto q1 = db->exec(
        "SELECT COUNT(*) FROM pragma_table_info('system_config') WHERE name='editable'");
    if (q1.next() && q1.value(0).toInt() == 0) {
        db->exec("DROP TABLE IF EXISTS system_config");
        Logger::info("Schema", "system_config 表结构已升级，旧表已删除");
    }

    // 迁移②：template_item 旧结构（仍含 relay_template_id 列）
    auto q2 = db->exec(
        "SELECT 1 FROM pragma_table_info('template_item') WHERE name='relay_template_id'");
    if (q2.next()) {
        db->exec("DROP TABLE IF EXISTS measure_record");
        db->exec("DROP TABLE IF EXISTS template_case_link");
        db->exec("DROP TABLE IF EXISTS template_item");
        db->exec("DROP TABLE IF EXISTS relay_template");
        Logger::info("Schema", "template_item 旧结构已删除，相关表将重建");
    }

    // 迁移③：sub_task / measure_record 新增 slot 列（多设备槽位路由，0基）
    // 已上线库无 slot 列，ALTER TABLE 幂等追加；新库由 schema.sql 建表自带。
    auto q3 = db->exec(
        "SELECT COUNT(*) FROM pragma_table_info('sub_task') WHERE name='slot'");
    if (q3.next() && q3.value(0).toInt() == 0) {
        db->exec("ALTER TABLE sub_task ADD COLUMN slot INTEGER DEFAULT -1");
        Logger::info("Schema", "sub_task 已追加 slot 列");
    }
    auto q4 = db->exec(
        "SELECT COUNT(*) FROM pragma_table_info('measure_record') WHERE name='slot'");
    if (q4.next() && q4.value(0).toInt() == 0) {
        db->exec("ALTER TABLE measure_record ADD COLUMN slot INTEGER DEFAULT -1");
        Logger::info("Schema", "measure_record 已追加 slot 列");
    }

    for (const QString &sql : createStatements())
        db->exec(sql);
    for (const QString &sql : seedStatements())
        db->exec(sql);
    return true;
}
