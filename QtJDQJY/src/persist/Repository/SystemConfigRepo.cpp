/**
* @file SystemConfigRepo.cpp
* @brief system_config 表 CRUD + 分类查询实现。
*
* Author : LiangJie
* Created: 2026-08-08
*/
#include "SystemConfigRepo.h"
#include "persist/Database.h"
#include "persist/DaoHelper.h"
#include "persist/TransactionGuard.h"

#include <QSqlQuery>
#include <QVariant>

/**
 * @brief Meyers 单例（参见 UserRepo::instance 的注释）。
 */
SystemConfigRepo *SystemConfigRepo::instance()
{
    static SystemConfigRepo inst;
    return &inst;
}

// bool01 见 persist/DaoHelper.h
using DaoHelper::bool01;

QHash<QString, QString> SystemConfigRepo::findAll() const
{
    QHash<QString, QString> result;
    // 仅利用 queryRows 的遍历副作用，结果存到外层 QHash；返回值 QString 占位。
    DaoHelper::queryRows(Database::instance(),
        "SELECT key, value FROM system_config",
        {},
        [&result](const QSqlQuery &q) -> QString {
            result.insert(q.value(0).toString(), q.value(1).toString());
            return QString();
        });
    return result;
}

/**
 * @brief 按 key 查询单条配置；未命中时返回 defaultValue。
 *
 * 此函数有意不迁移到 DaoHelper::queryOne<QString>：
 * queryOne 无法区分"查到空字符串值"和"未命中"，返回的都是默认构造值，
 * 会把合法的空值错误地替换成 defaultValue。
 */
QString SystemConfigRepo::value(const QString &key, const QString &defaultValue) const
{
    auto q = Database::instance()->prepare("SELECT value FROM system_config WHERE key=?");
    q.addBindValue(key);
    if (!q.exec()) {
        DaoHelper::logQueryError(QStringLiteral("FIND_SYSTEM_CONFIG"), q.lastQuery(), q);
        return defaultValue;
    }
    if (!q.next())
        return defaultValue;
    return q.value(0).toString();
}

/**
 * @brief 写入单个配置键值对（INSERT OR REPLACE），并自动记录 updated_at。
 */
bool SystemConfigRepo::setValue(const QString &key, const QString &value)
{
    return DaoHelper::execUpdate(Database::instance(),
        "INSERT INTO system_config (key, value, updated_at)"
        " VALUES (?, ?, datetime('now'))"
        " ON CONFLICT(key) DO UPDATE SET"
        " value=excluded.value, updated_at=excluded.updated_at",
        QVariantList{key, value});
}

/**
 * @brief 按分类读取配置列表，返回 (label, value) 对。
 *
 * 注：Qt 6 中 QPair 等价于 std::pair，故用 {} 大括号构造返回值。
 */
QList<QPair<QString, QString>> SystemConfigRepo::findByCategory(const QString &category) const
{
    return DaoHelper::queryRows(Database::instance(),
        "SELECT description, value FROM system_config"
        " WHERE category=? ORDER BY sort_order, key",
        QVariantList{category},
        [](const QSqlQuery &q) -> QPair<QString, QString> {
            return { q.value(0).toString(), q.value(1).toString() };
        });
}

/** @brief 事务批量写入：所有 key/value 通过一次事务确保原子性。 */
bool SystemConfigRepo::setValues(const QHash<QString, QString> &kv)
{
    TransactionGuard tx(Database::instance());
    if (!tx) return false;       // 事务开启失败
    for (auto it = kv.cbegin(); it != kv.cend(); ++it) {
        if (!DaoHelper::execUpdate(Database::instance(),
                "INSERT INTO system_config (key, value, updated_at)"
                " VALUES (?, ?, datetime('now'))"
                " ON CONFLICT(key) DO UPDATE SET"
                " value=excluded.value, updated_at=excluded.updated_at",
                QVariantList{it.key(), it.value()})) {
            tx.rollback();
            return false;
        }
    }
    return tx.commit();
}
