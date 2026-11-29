/**
* @file DaoHelper.h
* @brief Header-only 模板工具：消除 Repo 层 prepare→bind→exec→read 的重复样板。
*
* 设计要点：
*  - SQL 形参用 template 参数，body 内显式 `QString(sql)` 转换，使得
*    `const char[]` 字面量、`QString`、`QStringView` 等可隐式/显式转换的
*    类型都能被接受，绕开 MSVC 模板参数推导阶段不应用隐式转换的坑。
*  - DAO 函数形参仅保留 (Database*, SQL, binds, fromRow)；caller 通过 lambda
*    闭包捕获外部状态（QObject* parent、QHash 容器等）。
*  - fromRow 统一接受 (const QSqlQuery &)，SFINAE 推导返回类型。
*
* 使用示例：
* @code
*   // INSERT 返回自增 ID
*   int id = DaoHelper::execInsert(db, "INSERT INTO t (a,b) VALUES (?,?)",
*                                  {"x", 1});
*
*   // UPDATE/DELETE 返回成功
*   bool ok = DaoHelper::execUpdate(db, "DELETE FROM t WHERE id=?", {42});
*
*   // 查询多行
*   auto list = DaoHelper::queryRows<TestCase *>(
*       db, "SELECT test_case_id, name FROM test_case", {},
*       [parent](const QSqlQuery &q) -> TestCase * { ... });
*
*   // 查询单行
*   auto *obj = DaoHelper::queryOne<User>(
*       db, "SELECT user_id, username FROM user WHERE username=?",
*       {username},
*       [](const QSqlQuery &q) -> User { ... });
* @endcode
*/
#ifndef DAOHELPER_H
#define DAOHELPER_H

#include <QList>
#include <QDateTime>
#include <QDebug>
#include <QMetaType>
#include <QSqlError>
#include <QString>
#include <QSqlQuery>
#include <QTimeZone>
#include <QVariant>
#include <type_traits>
#include <utility>
#include "Database.h"

namespace DaoHelper {

/**
 * @brief 统一记录 Repository SQL 错误，保留 SQL 文本与驱动错误详情。
 * @param operation 当前持久化操作名称。
 * @param sql       执行失败的 SQL 文本。
 * @param query     产生错误的查询对象。
 */
inline void logQueryError(const QString &operation,
                          const QString &sql,
                          const QSqlQuery &query)
{
    qWarning().noquote()
        << QStringLiteral("[Persist][%1] %2 | SQL=%3")
               .arg(operation, query.lastError().text(), sql);
}

// ========== 无查询结果的执行操作 ==========

/**
 * @brief 执行 INSERT 语句并返回自增主键。
 * @param sql 允许 const char[] / QString / QStringView 等可直接
 *            转换为 QString 的类型。
 */
template <typename Sql>
inline int execInsert(Database *db, const Sql &sql, const QVariantList &binds)
{
    if (!db)
        return -1;
    const QString sqlText(sql);
    auto q = db->prepare(sqlText);
    for (const auto &v : binds)
        q.addBindValue(v);
    if (!q.exec()) {
        logQueryError(QStringLiteral("INSERT"), sqlText, q);
        return -1;
    }
    return q.lastInsertId().toInt();
}

/**
 * @brief 执行 UPDATE/DELETE 语句，仅返回是否成功。
 */
template <typename Sql>
inline bool execUpdate(Database *db, const Sql &sql, const QVariantList &binds)
{
    if (!db)
        return false;
    const QString sqlText(sql);
    auto q = db->prepare(sqlText);
    for (const auto &v : binds)
        q.addBindValue(v);
    if (!q.exec()) {
        logQueryError(QStringLiteral("UPDATE/DELETE"), sqlText, q);
        return false;
    }
    return true;
}

// ========== 带结果映射的查询操作 ==========

/**
 * @brief 查询单行数据。
 * @tparam FromRow  可调用对象：T(const QSqlQuery &)。
 */
template <typename FromRow, typename Sql>
auto queryOne(Database *db, const Sql &sql, const QVariantList &binds,
              FromRow &&fromRow)
    -> decltype(fromRow(std::declval<const QSqlQuery &>()))
{
    if (!db)
        return {};
    const QString sqlText(sql);
    auto q = db->prepare(sqlText);
    for (const auto &v : binds)
        q.addBindValue(v);
    if (!q.exec()) {
        logQueryError(QStringLiteral("QUERY_ONE"), sqlText, q);
        return {};
    }
    if (!q.next())
        return {};
    return fromRow(q);
}

/**
 * @brief 查询多行数据，返回结果列表。
 * @tparam FromRow  可调用对象：T(const QSqlQuery &)。
 */
template <typename FromRow, typename Sql>
auto queryRows(Database *db, const Sql &sql, const QVariantList &binds,
               FromRow &&fromRow)
{
    using T = std::decay_t<decltype(fromRow(std::declval<const QSqlQuery &>()))>;
    QList<T> result;
    if (!db)
        return result;
    const QString sqlText(sql);
    auto q = db->prepare(sqlText);
    for (const auto &v : binds)
        q.addBindValue(v);
    if (!q.exec()) {
        logQueryError(QStringLiteral("QUERY_ROWS"), sqlText, q);
        return result;
    }
    while (q.next())
        result.append(fromRow(q));
    return result;
}

// ========== 共享 SQL 值处理 ==========

/** @brief bool → SQL int(1/0) */
inline int bool01(bool v) { return v ? 1 : 0; }

/** @brief 关键字加 %% 通配符，用于 LIKE 查询。 */
inline QString likeOf(const QString &kw)
{
    return QStringLiteral("%") + kw + QStringLiteral("%");
}

/**
 * @brief 将负值转换为带整数类型信息的SQL NULL。
 * @param v 可选整数值；负数表示业务层未配置。
 * @return 非负值返回整数QVariant，否则返回可被Qt 6 SQL驱动稳定识别的NULL。
 */
inline QVariant nullIfNeg(int v)
{
    return v < 0 ? QVariant(QMetaType::fromType<int>()) : QVariant(v);
}

/**
 * @brief 将无效时间转换为带QDateTime类型信息的SQL NULL。
 * @param dt 可选时间值。
 * @return 有效时间返回原值，否则返回带类型的NULL。
 */
inline QVariant nullIfInvalid(const QDateTime &dt)
{
    return dt.isValid()
               ? QVariant(dt)
               : QVariant(QMetaType::fromType<QDateTime>());
}

/**
 * @brief 把数据库时间列读成本地时间。
 *
 * 时间列有两种文本：C++ 绑定 QDateTime 写入的 ISO 文本（本地时间，带 'T'），以及
 * SQLite CURRENT_TIMESTAMP 写入的 "YYYY-MM-DD HH:MM:SS"（UTC，无时区标记）。
 * 后者直接 QVariant::toDateTime() 会被当成本地时间，在东八区慢 8 小时。
 * @param value 查询返回的时间列。
 * @return 本地时间；列为空或无法解析时返回无效时间。
 */
inline QDateTime storedDateTime(const QVariant &value)
{
    const QString text = value.toString().trimmed();
    if (!text.isEmpty() && !text.contains(QLatin1Char('T'))) {
        const QDateTime wallClock =
            QDateTime::fromString(text.left(19), QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        if (wallClock.isValid())
            return QDateTime(wallClock.date(), wallClock.time(), QTimeZone::UTC).toLocalTime();
    }
    return value.toDateTime().toLocalTime();
}

/** @brief 本地时间换成 UTC 文本 "YYYY-MM-DD HH:MM:SS"，与 utcTextExpression() 的结果可比。 */
inline QString utcText(const QDateTime &local)
{
    return local.toUTC().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
}

/**
 * @brief 生成把时间列归一化为 UTC 文本 "YYYY-MM-DD HH:MM:SS" 的 SQL 表达式。
 *
 * 时间列两种文本并存（见 storedDateTime），不能直接与绑定参数做字符串比较：驱动把
 * QDateTime 写成带 'T' 的 ISO 文本，与空格分隔的文本比较时同一天的记录会被整体排除。
 * @param column 列名或任意返回时间文本的 SQL 表达式。
 */
inline QString utcTextExpression(const QString &column)
{
    const QString plain = QStringLiteral("replace(substr(%1,1,19),'T',' ')").arg(column);
    return QStringLiteral(
               "CASE WHEN instr(%1,'T')>0 THEN datetime(%2,'utc') ELSE datetime(%2) END")
        .arg(column, plain);
}

} // namespace DaoHelper

#endif // DAOHELPER_H
