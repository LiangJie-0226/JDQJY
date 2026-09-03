/**
 * @file UserRepo.cpp
 * @brief user 表 CRUD + 鉴权查询实现。
 *
 * Author : LiangJie
 * Created: 2026-08-08
 */
#include "UserRepo.h"
#include "persist/Database.h"
#include "persist/DaoHelper.h"
#include "persist/TransactionGuard.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QSqlQuery>
#include <QVariant>

// ========== 单例 ==========

/**
 * @brief Meyers 单例：第一次调用时构造，进程结束析构。
 *
 * 设计权衡：
 *   - 不使用 std::call_once 显式同步（C++17 magic statics 已保证线程安全）
 *   - 由于构造函数为 default，无线程局部状态泄漏风险
 *   - 进程退出顺序未定义，但本类只持有公共 DB 句柄；DB::instance()
 *     在其他静态析构时仍可用（Qt 自带 QtCore::QCoreApplication 静态析构兜底）
 */
UserRepo *UserRepo::instance()
{
    static UserRepo inst;
    return &inst;
}

// ========== 静态行映射 & 工具 ==========

namespace {

/** @brief SHA-256 密码哈希（Hex 编码）；生产应使用 PBKDF2/bcrypt 等带盐算法。 */
QString sha256(const QString &s)
{
    return QCryptographicHash::hash(s.toUtf8(), QCryptographicHash::Sha256).toHex();
}

/**
 * @brief 把 SELECT 结果的当前行转换为 User 值对象（不做 new）。
 *
 * 注：User 是 POD 结构体（公开字段），无 setter，故采用直接赋值。
 */
User userFromQuery(const QSqlQuery &q)
{
    User u;
    u.userId       = q.value("user_id").toInt();
    u.username     = q.value("username").toString();
    u.passwordHash = q.value("password_hash").toString();
    u.displayName  = q.value("display_name").toString();
    u.role         = q.value("role").toString();
    u.createdAt    = q.value("created_at").toString();
    u.updatedAt    = q.value("updated_at").toString();
    u.lastLogin    = q.value("last_login").toString();
    return u;
}

// bool01 见 persist/DaoHelper.h
using DaoHelper::bool01;

} // namespace

User UserRepo::findByUsername(const QString &username) const
{
    return DaoHelper::queryOne(Database::instance(),
        "SELECT user_id, username, password_hash, display_name, role,"
        "       created_at, updated_at, last_login"
        " FROM user WHERE username=?",
        QVariantList{username},
        [](const QSqlQuery &q) -> User {
            return userFromQuery(q);
        });
}

QList<User> UserRepo::findAll() const
{
    return DaoHelper::queryRows(Database::instance(),
        "SELECT user_id, username, password_hash, display_name, role,"
        "       created_at, updated_at, last_login"
        " FROM user"
        " ORDER BY CASE role WHEN 'admin' THEN 0 ELSE 1 END, username",
        {},
        [](const QSqlQuery &q) -> User {
            return userFromQuery(q);
        });
}

bool UserRepo::createUser(const QString &username,
                          const QString &password,
                          const QString &displayName,
                          const QString &role)
{
    const QString now = QDateTime::currentDateTime().toString(Qt::ISODate);
    QVariantList binds {
        username.trimmed(), sha256(password), displayName.trimmed(),
        role, now, now
    };
    return DaoHelper::execInsert(Database::instance(),
        "INSERT INTO user"
        " (username, password_hash, display_name, role, created_at, updated_at)"
        " VALUES (?, ?, ?, ?, ?, ?)", binds) >= 0;
}

bool UserRepo::updateLastLogin(int userId)
{
    const QString now = QDateTime::currentDateTime().toString(Qt::ISODate);
    return DaoHelper::execUpdate(Database::instance(),
        "UPDATE user SET last_login=?, updated_at=? WHERE user_id=?",
        QVariantList{now, now, userId});
}

/**
 * @brief 更新显示名、角色；password 非空时同时重置密码（哈希存储）。
 *
 * 有意保留原始 prepare 模式：需要判断 numRowsAffected == 1 区分"用户不存在"与"更新失败"，
 * DaoHelper::execUpdate 只返回 bool，无法表达该语义。
 */
bool UserRepo::updateUser(int userId,
                          const QString &displayName,
                          const QString &role,
                          const QString &password)
{
    const QString now = QDateTime::currentDateTime().toString(Qt::ISODate);
    QString sqlText = "UPDATE user SET display_name=?, role=?, updated_at=?";
    QVariantList binds { displayName.trimmed(), role, now };
    if (!password.isEmpty()) {
        sqlText += ", password_hash=?";
        binds << sha256(password);
    }
    sqlText += " WHERE user_id=?";
    binds << userId;

    auto q = Database::instance()->prepare(sqlText);
    for (const auto &v : binds) q.addBindValue(v);
    if (!q.exec()) {
        DaoHelper::logQueryError(QStringLiteral("UPDATE_USER"), sqlText, q);
        return false;
    }
    if (q.numRowsAffected() != 1) {
        qDebug() << "UserRepo::updateUser: 未命中 user_id=" << userId;
        return false;
    }
    return true;
}

bool UserRepo::deleteUser(int userId)
{
    auto q = Database::instance()->prepare("DELETE FROM user WHERE user_id=?");
    q.addBindValue(userId);
    if (!q.exec()) {
        DaoHelper::logQueryError(QStringLiteral("DELETE_USER"), q.lastQuery(), q);
        return false;
    }
    return q.numRowsAffected() == 1;
}

/** @brief 首次启动时插入默认 admin/operator；存在则跳过。 */
void UserRepo::seedDefaultUsers()
{
    TransactionGuard tx(Database::instance());
    if (!tx) {
        qWarning() << "UserRepo::seedDefaultUsers: failed to begin transaction";
        return;
    }
    // admin
    if (DaoHelper::execInsert(Database::instance(),
            "INSERT OR IGNORE INTO user"
            " (username, password_hash, display_name, role, created_at, updated_at)"
            " VALUES ('admin', ?, '系统管理员', 'admin', ?, ?)",
            QVariantList{sha256("admin123"),
                         QDateTime::currentDateTime().toString(Qt::ISODate),
                         QDateTime::currentDateTime().toString(Qt::ISODate)}) < 0)
    {
        tx.rollback();
        return;
    }
    // operator
    if (DaoHelper::execInsert(Database::instance(),
            "INSERT OR IGNORE INTO user"
            " (username, password_hash, display_name, role, created_at, updated_at)"
            " VALUES ('operator', ?, '默认操作员', 'operator', ?, ?)",
            QVariantList{sha256("operator"),
                         QDateTime::currentDateTime().toString(Qt::ISODate),
                         QDateTime::currentDateTime().toString(Qt::ISODate)}) < 0)
    {
        tx.rollback();
        return;
    }
    if (!tx.commit())
        qWarning() << "UserRepo::seedDefaultUsers: commit failed";
}
