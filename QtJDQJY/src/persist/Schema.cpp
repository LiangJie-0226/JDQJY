#include "Schema.h"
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
