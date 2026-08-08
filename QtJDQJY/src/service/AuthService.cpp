/**
 * @file AuthService.cpp
 * @brief AuthService 实现：认证逻辑 + UserRepo 转发。
 */
#include "AuthService.h"
#include "persist/Repository/UserRepo.h"
#include <QCryptographicHash>

AuthService *AuthService::instance()
{
    static AuthService inst;
    return &inst;
}

AuthService::AuthService(QObject *parent) : QObject(parent) {}

QString AuthService::hashPassword(const QString &plaintext)
{
    return QCryptographicHash::hash(plaintext.toUtf8(), QCryptographicHash::Sha256).toHex();
}

/**
 * @brief 登录验证：依次校验非空、账号存在、密码哈希，成功后更新最后登录时间并发射 loginSucceeded。
 */
User AuthService::login(const QString &username, const QString &password)
{
    if (username.isEmpty() || password.isEmpty()) {
        emit loginFailed("账号和密码不能为空");
        return {};
    }
    User u = UserRepo::instance()->findByUsername(username);
    if (!u.isValid()) {
        emit loginFailed("账号不存在");
        return {};
    }
    if (u.passwordHash != hashPassword(password)) {
        emit loginFailed("密码错误");
        return {};
    }
    UserRepo::instance()->updateLastLogin(u.userId);
    m_currentUser = u;
    emit loginSucceeded(u);
    return u;
}

void AuthService::logout()
{
    if (!m_currentUser.isValid())
        return;

    m_currentUser = {};
    emit loggedOut();
}

QList<User> AuthService::allUsers() const
{
    return UserRepo::instance()->findAll();
}

bool AuthService::createUser(const QString &username, const QString &password,
                             const QString &displayName, const QString &role)
{
    return UserRepo::instance()->createUser(username, password, displayName, role);
}

bool AuthService::updateUser(int userId, const QString &displayName,
                             const QString &role, const QString &password)
{
    return UserRepo::instance()->updateUser(userId, displayName, role, password);
}

bool AuthService::deleteUser(int userId)
{
    return UserRepo::instance()->deleteUser(userId);
}
