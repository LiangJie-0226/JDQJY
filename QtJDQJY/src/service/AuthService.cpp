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
