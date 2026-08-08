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
    static AuthService *instance();

    // 登录验证：成功返回有效 User，失败返回 User{isValid()==false} 并发射 loginFailed
    User login(const QString &username, const QString &password);
    void logout();

    const User &currentUser() const { return m_currentUser; }
    bool isLoggedIn() const { return m_currentUser.isValid(); }

    static QString hashPassword(const QString &plaintext);

    // ===== 用户管理（转发 UserRepo；内置 admin 保护规则由 Repo 保证） =====
    QList<User> allUsers() const;
    bool createUser(const QString &username, const QString &password,
                    const QString &displayName, const QString &role);
    bool updateUser(int userId, const QString &displayName,
                    const QString &role, const QString &password = QString());
    bool deleteUser(int userId);

signals:
    void loginSucceeded(const User &user);
    void loginFailed(const QString &reason);
    void loggedOut();

private:
    explicit AuthService(QObject *parent = nullptr);
    User m_currentUser;
};

#endif // AUTHSERVICE_H
