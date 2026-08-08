#ifndef USER_H
#define USER_H

#include <QString>

struct User {
    int     userId       = 0;
    QString username;
    QString passwordHash;
    QString displayName;
    QString role;        // "admin" | "operator"
    QString createdAt;
    QString updatedAt;
    QString lastLogin;

    bool isValid() const { return userId > 0; }
};

#endif // USER_H
