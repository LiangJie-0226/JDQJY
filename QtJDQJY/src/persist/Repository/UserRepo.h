/**
 * @file UserRepo.h
 * @brief user 表数据访问对象（单例）。
 *
 * 提供用户查询、创建、更新、删除与最近登录时间维护；
 * 密码统一以 SHA-256 散列存储；内置 admin 账号受保护，不可修改或删除。
 */
#ifndef USERREPO_H
#define USERREPO_H

#include "model/User.h"
#include <QList>
#include <QString>

class UserRepo
{
public:
    /**
     * @brief 获取单例实例（惰性创建）。
     * @return 单例指针。
     */
    static UserRepo *instance();

    /**
     * @brief 按用户名查询用户。
     * @param username 登录账号。
     * @return 查到时返回填充的 User；不存在返回默认构造的 User。
     */
    User findByUsername(const QString &username) const;

    /**
     * @brief 查询全部用户（admin 角色排最前，其余按用户名升序）。
     * @return User 结构列表。
     */
    QList<User> findAll() const;

    /**
     * @brief 创建用户：密码 SHA-256 存储，创建/更新时间取当前时间。
     * @param username    登录账号（唯一）。
     * @param password    明文密码，自动 SHA-256 散列。
     * @param displayName 显示名称。
     * @param role        角色（admin/operator）。
     * @return 插入成功返回 true。
     */
    bool createUser(const QString &username,
                    const QString &password,
                    const QString &displayName,
                    const QString &role);

    /**
     * @brief 更新显示名与角色；password 非空时同时重置密码。
     * @param userId      用户主键。
     * @param displayName 新显示名。
     * @param role        新角色。
     * @param password    新密码（空字符串表示不修改密码）。
     * @return 成功影响行时返回 true。
     * @note 内置 admin 不可被修改。
     */
    bool updateUser(int userId,
                    const QString &displayName,
                    const QString &role,
                    const QString &password = QString());

    /**
     * @brief 删除用户。
     * @param userId 用户主键。
     * @return 成功删除返回 true。
     * @note 内置 admin 不可删除。
     */
    bool deleteUser(int userId);

    /**
     * @brief 更新最近登录时间为当前时间。
     * @param userId 用户主键。
     * @return 更新成功返回 true。
     */
    bool updateLastLogin(int userId);

    /**
     * @brief 插入默认账号（admin + operator），幂等：已存在则跳过。
     */
    void seedDefaultUsers();

private:
    UserRepo() = default;
};

#endif // USERREPO_H
