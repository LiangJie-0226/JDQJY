/**
 * @file Schema.h
 * @brief 数据库结构定义类。
 *
 * 集中管理所有建表语句（CREATE TABLE / INDEX）和种子数据。
 * 开发阶段不维护旧结构迁移：不兼容数据库直接按当前 SQL 资源覆盖重建。
 */
#ifndef SCHEMA_H
#define SCHEMA_H

#include <QStringList>
class Schema
{
public:
    /** @brief 从资源文件读取并返回所有建表/建索引语句。 */
    static QStringList createStatements();

    /** @brief 返回种子数据插入语句（INSERT OR IGNORE，幂等）。 */
    static QStringList seedStatements();

    /**
     * @brief 打开数据库并保证结构就绪；不兼容开发库直接覆盖重建。
     *
     * 数据库初始化的唯一入口（仅由 main() 调用一次）。
     * 当前结构重复启动安全；旧结构中的开发数据不会保留。
     *
     * @param dbPath 数据库文件路径
     * @param error  打开失败时输出错误描述（可空）
     * @return 初始化成功返回 true；打开失败返回 false（调用方决定是否继续启动）
     */
    static bool ensureInitialized(const QString &dbPath, QString *error = nullptr);
};

#endif // SCHEMA_H
