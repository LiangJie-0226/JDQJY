/**
 * @file User.h
 * @brief 系统用户业务模型（对应 user 表）。
 *
 * 纯 POD 结构，承载登录认证与用户管理界面的用户数据。
 */
#ifndef USER_H
#define USER_H

#include <QString>

/**
 * @brief 系统用户记录。
 *
 * role 取值 "admin" / "operator"；时间字段为数据库文本格式。
 */
struct User {
    int     userId       = 0;  ///< 用户主键 ID，<=0 表示无效记录
    QString username;          ///< 登录用户名
    QString passwordHash;      ///< 密码哈希（不存明文）
    QString displayName;       ///< 界面显示名称
    QString role;              ///< 角色："admin" | "operator"
    QString createdAt;         ///< 创建时间
    QString updatedAt;         ///< 最后更新时间
    QString lastLogin;         ///< 最后登录时间

    /// 判断用户记录是否有效（已持久化）。
    bool isValid() const { return userId > 0; }
};

#endif // USER_H
