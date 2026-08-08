#ifndef USERREPO_H
#define USERREPO_H

#include "model/User.h"
#include <QList>
#include <QString>

/**
 * @file UserRepo.h
 * @brief user 表数据访问对象（单例）。
 *
 * 提供用户查询、创建、更新、删除与最近登录时间维护；
 * 密码统一以 SHA-256 散列存储；内置 admin 账号受保护，不可修改或删除。
 */
class UserRepo
{
public:
    /// 获取单例实例。
    static UserRepo *instance();

    /// 按用户名查询用户；不存在返回默认构造的 User
    User findByUsername(const QString &username) const;
    /// 查询全部用户（admin 角色排最前，其余按用户名升序）
    QList<User> findAll() const;
    /// 创建用户：密码 SHA-256 存储，创建/更新时间取当前时间
    bool createUser(const QString &username,
                    const QString &password,
                    const QString &displayName,
                    const QString &role);
    /// 更新显示名与角色；password 非空时同时重置密码；内置 admin 不可被修改
    bool updateUser(int userId,
                    const QString &displayName,
                    const QString &role,
                    const QString &password = QString());
    /// 删除用户；内置 admin 不可删除
    bool deleteUser(int userId);
    /// 更新最近登录时间为当前时间
    bool updateLastLogin(int userId);
    /// 插入默认账号（幂等，已存在则跳过）
    void seedDefaultUsers();

private:
    UserRepo() = default;
};

#endif // USERREPO_H
