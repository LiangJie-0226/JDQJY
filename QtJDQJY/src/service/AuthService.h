#ifndef AUTHSERVICE_H
#define AUTHSERVICE_H

#include <QObject>
#include "model/User.h"

/**
 * @class AuthService
 * @brief 登录认证服务（单例）。
 *
 * 验证用户名/密码，维护当前登录用户状态。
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

signals:
    void loginSucceeded(const User &user);
    void loginFailed(const QString &reason);
    void loggedOut();

private:
    explicit AuthService(QObject *parent = nullptr);
    User m_currentUser;
};

#endif // AUTHSERVICE_H
