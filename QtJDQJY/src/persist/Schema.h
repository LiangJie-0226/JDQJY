#ifndef SCHEMA_H
#define SCHEMA_H

#include <QStringList>

/**
 * @class Schema
 * @brief 数据库结构定义类。
 *
 * 集中管理所有建表语句（CREATE TABLE / INDEX）和种子数据，
 * 供 Database 初始化时调用。无版本迁移逻辑，数据库始终以
 * 当前 schema.sql 为准（IF NOT EXISTS 幂等建表）。
 */
class Schema
{
public:
    /** @brief 从资源文件读取并返回所有建表/建索引语句。 */
    static QStringList createStatements();

    /** @brief 返回种子数据插入语句（INSERT OR IGNORE，幂等）。 */
    static QStringList seedStatements();
};

#endif // SCHEMA_H
