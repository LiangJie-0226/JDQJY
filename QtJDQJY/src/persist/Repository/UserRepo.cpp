/**
 * @file UserRepo.cpp
 * @brief UserRepo 实现：user 表读写、SHA-256 密码散列与默认账号种子。
 */
#include "UserRepo.h"
#include "persist/Database.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QSqlQuery>

namespace {
/// 将查询当前行按固定列序映射为 User 结构（列序见各 SELECT 语句）。
User userFromQuery(const QSqlQuery &q)
{
    User u;
    u.userId       = q.value(0).toInt();
    u.username     = q.value(1).toString();
    u.passwordHash = q.value(2).toString();
    u.displayName  = q.value(3).toString();
    u.role         = q.value(4).toString();
    u.createdAt    = q.value(5).toString();
    u.updatedAt    = q.value(6).toString();
    u.lastLogin    = q.value(7).toString();
    return u;
}
}

/// 计算字符串的 SHA-256 十六进制散列（用于密码存储）。
static QString sha256(const QString &text)
{
    return QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256).toHex();
}

UserRepo *UserRepo::instance()
{
    static UserRepo inst;
    return &inst;
}

User UserRepo::findByUsername(const QString &username) const
{
    // 使用预处理语句，防止 SQL 注入
    auto q = Database::instance()->prepare(
        "SELECT user_id, username, password_hash, display_name, role, "
        "       created_at, updated_at, last_login "
        "FROM user WHERE username=?");
    q.addBindValue(username);
    if (!q.exec() || !q.next()) return {};

    return userFromQuery(q);
}

QList<User> UserRepo::findAll() const
{
    QList<User> users;
    auto q = Database::instance()->prepare(
        "SELECT user_id, username, password_hash, display_name, role, "
        "       created_at, updated_at, last_login "
        "FROM user "
        "ORDER BY CASE role WHEN 'admin' THEN 0 ELSE 1 END, username");
    if (!q.exec()) return users;

    while (q.next())
        users.append(userFromQuery(q));
    return users;
}

bool UserRepo::createUser(const QString &username,
                          const QString &password,
                          const QString &displayName,
                          const QString &role)
{
    const QString now = QDateTime::currentDateTime().toString(Qt::ISODate);
    auto q = Database::instance()->prepare(
        "INSERT INTO user "
        "(username, password_hash, display_name, role, created_at, updated_at) "
        "VALUES (?, ?, ?, ?, ?, ?)");
    q.addBindValue(username.trimmed());
    q.addBindValue(sha256(password));
    q.addBindValue(displayName.trimmed());
    q.addBindValue(role);
    q.addBindValue(now);
    q.addBindValue(now);
    return q.exec();
}

bool UserRepo::updateUser(int userId,
                          const QString &displayName,
                          const QString &role,
                          const QString &password)
{
    const QString now = QDateTime::currentDateTime().toString(Qt::ISODate);
    if (password.isEmpty()) {
        // 不重置密码的分支；WHERE 排除内置 admin，防止默认管理员被改名或降权
        auto q = Database::instance()->prepare(
            "UPDATE user "
            "SET display_name=?, role=?, updated_at=? "
            "WHERE user_id=? AND username<>'admin'");
        q.addBindValue(displayName.trimmed());
        q.addBindValue(role);
        q.addBindValue(now);
        q.addBindValue(userId);
        return q.exec() && q.numRowsAffected() > 0;
    }

    // password 非空：同时重置密码散列；同样保护内置 admin
    auto q = Database::instance()->prepare(
        "UPDATE user "
        "SET display_name=?, role=?, password_hash=?, updated_at=? "
        "WHERE user_id=? AND username<>'admin'");
    q.addBindValue(displayName.trimmed());
    q.addBindValue(role);
    q.addBindValue(sha256(password));
    q.addBindValue(now);
    q.addBindValue(userId);
    return q.exec() && q.numRowsAffected() > 0;
}

bool UserRepo::deleteUser(int userId)
{
    // WHERE 排除内置 admin，保证默认管理员账号不可删除
    auto q = Database::instance()->prepare(
        "DELETE FROM user WHERE user_id=? AND username<>'admin'");
    q.addBindValue(userId);
    return q.exec() && q.numRowsAffected() > 0;
}

bool UserRepo::updateLastLogin(int userId)
{
    auto q = Database::instance()->prepare(
        "UPDATE user SET last_login=?, updated_at=? WHERE user_id=?");
    const QString now = QDateTime::currentDateTime().toString(Qt::ISODate);
    q.addBindValue(now);
    q.addBindValue(now);
    q.addBindValue(userId);
    return q.exec();
}

void UserRepo::seedDefaultUsers()
{
    struct SeedEntry {
        const char *username;
        const char *password;
        const char *displayName;
        const char *role;
    };
    static const SeedEntry seeds[] = {
        { "admin",    "admin123",    "管理员", "admin"    },
        { "operator", "operator123", "操作员", "operator" },
    };
    for (const auto &s : seeds) {
        auto q = Database::instance()->prepare(
            "INSERT OR IGNORE INTO user "
            "(username, password_hash, display_name, role) "
            "VALUES (?, ?, ?, ?)");
        q.addBindValue(QString(s.username));
        q.addBindValue(sha256(QString(s.password)));
        q.addBindValue(QString(s.displayName));
        q.addBindValue(QString(s.role));
        q.exec();
    }
}
