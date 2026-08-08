#ifndef USERREPO_H
#define USERREPO_H

#include "model/User.h"
#include <QList>
#include <QString>

/**
 * @class UserRepo
 * @brief user 表数据访问对象（单例）。
 */
class UserRepo
{
public:
    static UserRepo *instance();

    User findByUsername(const QString &username) const;
    QList<User> findAll() const;
    bool createUser(const QString &username,
                    const QString &password,
                    const QString &displayName,
                    const QString &role);
    bool updateUser(int userId,
                    const QString &displayName,
                    const QString &role,
                    const QString &password = QString());
    bool deleteUser(int userId);
    bool updateLastLogin(int userId);
    // 插入默认账号（幂等，已存在则跳过）
    void seedDefaultUsers();

private:
    UserRepo() = default;
};

#endif // USERREPO_H
