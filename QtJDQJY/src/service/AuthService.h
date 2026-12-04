/**
 * @file AuthService.h
 * @brief 登录认证与用户管理服务（单例）。
 */
#ifndef AUTHSERVICE_H
#define AUTHSERVICE_H

#include <QObject>
#include <QList>
#include "model/User.h"

/**
 * @class AuthService
 * @brief 登录认证与用户管理服务（单例）。
 *
 * 验证用户名/密码，维护当前登录用户状态；
 * 同时承载用户 CRUD，供系统设置页使用（UI 不直接访问 UserRepo）。
 */
class AuthService : public QObject
{
    Q_OBJECT
public:
    /** @brief 获取全局单例。 */
    static AuthService *instance();

    /**
     * @brief 登录验证。
     * @param username 登录账号
     * @param password 明文密码（内部做 SHA-256 比对）
     * @return 成功返回有效 User；失败返回无效 User（isValid()==false）并发射 loginFailed
     */
    User login(const QString &username, const QString &password);

    bool restoreSession();

    /** @brief 注销当前用户并发射 loggedOut（未登录时为空操作）。 */
    void logout();

    /** @brief 当前登录用户（未登录时返回无效 User）。 */
    const User &currentUser() const { return m_currentUser; }

    /** @brief 计算明文密码的 SHA-256 哈希（小写十六进制）。 */
    static QString hashPassword(const QString &plaintext);

    // ===== 用户管理（转发 UserRepo；内置 admin 保护规则由 Repo 保证） =====
    /** @brief 全部用户列表。 */
    QList<User> allUsers() const;
    /**
     * @brief 新建用户。
     * @param username 登录账号（唯一）
     * @param password 明文密码
     * @param displayName 显示名称
     * @param role 角色标识
     * @return 成功返回 true；账号冲突等失败返回 false
     */
    bool createUser(const QString &username, const QString &password,
                    const QString &displayName, const QString &role);
    /**
     * @brief 更新用户资料。
     * @param userId 用户 ID
     * @param displayName 显示名称
     * @param role 角色标识
     * @param password 新明文密码；为空表示不修改密码
     * @return 成功返回 true
     */
    bool updateUser(int userId, const QString &displayName,
                    const QString &role, const QString &password = QString());
    /** @brief 删除用户（内置 admin 由 Repo 保护不可删）。 */
    bool deleteUser(int userId);

signals:
    void loginSucceeded(const User &user);   ///< 登录成功
    void loginFailed(const QString &reason); ///< 登录失败（携带原因）
    void loggedOut();                        ///< 已注销

private:
    explicit AuthService(QObject *parent = nullptr);
    User m_currentUser; ///< 当前登录用户（无效表示未登录）
};

#endif // AUTHSERVICE_H
