/**
 * @file AuthService.cpp
 * @brief AuthService 实现：认证逻辑 + UserRepo 转发。
 */
#include "AuthService.h"
#include "persist/Repository/UserRepo.h"
#include <QCryptographicHash>
#include <QSettings>
#include <QUuid>

namespace {
QString sessionProof(const User &user, const QString &token)
{
    return QCryptographicHash::hash((user.passwordHash + token).toUtf8(),
                                    QCryptographicHash::Sha256).toHex();
}
}

/**
 * @brief 获取 AuthService 单例（惰性创建）。
 * @return 单例指针。
 */
AuthService *AuthService::instance()
{
    static AuthService inst;
    return &inst;
}

AuthService::AuthService(QObject *parent) : QObject(parent) {}

/**
 * @brief 对明文密码做 SHA-256 散列并返回十六进制字符串。
 * @param plaintext 明文密码。
 * @return 64 位十六进制哈希。
 */
QString AuthService::hashPassword(const QString &plaintext)
{
    return QCryptographicHash::hash(plaintext.toUtf8(), QCryptographicHash::Sha256).toHex();
}

/**
 * @brief 登录验证：非空校验 → 账号存在性 → 密码 SHA-256 比对。
 * @param username 登录账号。
 * @param password 明文密码。
 * @return 成功返回 User 结构并 emit loginSucceeded；失败返回空 User 且 emit loginFailed。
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
    // 保存本机登录凭证；密码变更后校验失效，不保存明文密码。
    QSettings settings;
    const QString token = QUuid::createUuid().toString(QUuid::WithoutBraces);
    settings.setValue(QStringLiteral("login/sessionUser"), u.username);
    settings.setValue(QStringLiteral("login/sessionToken"), token);
    settings.setValue(QStringLiteral("login/sessionProof"), sessionProof(u, token));
    settings.sync();
    emit loginSucceeded(u);
    return u;
}

bool AuthService::restoreSession()
{
    QSettings settings;
    const QString account = settings.value(QStringLiteral("login/sessionUser")).toString();
    const QString token = settings.value(QStringLiteral("login/sessionToken")).toString();
    if (account.isEmpty() || token.isEmpty())
        return false;
    const User user = UserRepo::instance()->findByUsername(account);
    if (!user.isValid() || settings.value(QStringLiteral("login/sessionProof")).toString()
                                != sessionProof(user, token)) {
        logout();
        return false;
    }
    m_currentUser = user;
    UserRepo::instance()->updateLastLogin(user.userId);
    emit loginSucceeded(user);
    return true;
}

/**
 * @brief 登出当前用户，清除会话状态并发射 loggedOut。
 */
void AuthService::logout()
{
    QSettings settings;
    settings.remove(QStringLiteral("login/sessionUser"));
    settings.remove(QStringLiteral("login/sessionToken"));
    settings.remove(QStringLiteral("login/sessionProof"));
    settings.sync();
    if (!m_currentUser.isValid())
        return;

    m_currentUser = {};
    emit loggedOut();
}

/**
 * @brief 列出全部用户（管理员优先）。
 * @return User 结构列表。
 */
QList<User> AuthService::allUsers() const
{
    return UserRepo::instance()->findAll();
}

/**
 * @brief 创建新用户，明文密码自动 SHA-256 散列存储。
 * @param username    登录账号（唯一）。
 * @param password    明文密码。
 * @param displayName 显示名称。
 * @param role        角色（admin/operator）。
 * @return 插入成功返回 true。
 */
bool AuthService::createUser(const QString &username, const QString &password,
                             const QString &displayName, const QString &role)
{
    return UserRepo::instance()->createUser(username, password, displayName, role);
}

/**
 * @brief 编辑用户信息：displayName / role，可选重置密码。
 * @param userId      用户主键。
 * @param displayName 新显示名。
 * @param role        新角色。
 * @param password    新密码（空字符串表示不修改密码）。
 * @return 成功影响行时返回 true。
 */
bool AuthService::updateUser(int userId, const QString &displayName,
                             const QString &role, const QString &password)
{
    return UserRepo::instance()->updateUser(userId, displayName, role, password);
}

/**
 * @brief 删除用户（禁止删除内置 admin）。
 * @param userId 用户主键。
 * @return 成功删除返回 true。
 */
bool AuthService::deleteUser(int userId)
{
    return UserRepo::instance()->deleteUser(userId);
}
