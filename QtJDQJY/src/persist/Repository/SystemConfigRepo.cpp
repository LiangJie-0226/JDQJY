#include "SystemConfigRepo.h"
#include "persist/Database.h"
#include <QSqlQuery>

SystemConfigRepo *SystemConfigRepo::instance()
{
    static SystemConfigRepo inst;
    return &inst;
}

QHash<QString, QString> SystemConfigRepo::findAll() const
{
    QHash<QString, QString> result;
    auto q = Database::instance()->prepare("SELECT key, value FROM system_config");
    if (!q.exec()) return result;
    while (q.next()) {
        result.insert(q.value(0).toString(), q.value(1).toString());
    }
    return result;
}

QString SystemConfigRepo::value(const QString &key, const QString &defaultValue) const
{
    auto q = Database::instance()->prepare("SELECT value FROM system_config WHERE key=?");
    q.addBindValue(key);
    if (!q.exec() || !q.next()) return defaultValue;
    return q.value(0).toString();
}

bool SystemConfigRepo::setValue(const QString &key, const QString &value)
{
    auto q = Database::instance()->prepare(
        "INSERT INTO system_config (key, value, updated_at) "
        "VALUES (?, ?, datetime('now')) "
        "ON CONFLICT(key) DO UPDATE SET "
        "value=excluded.value, updated_at=excluded.updated_at");
    q.addBindValue(key);
    q.addBindValue(value);
    return q.exec();
}

bool SystemConfigRepo::setValues(const QHash<QString, QString> &values)
{
    if (values.isEmpty()) return true;

    // P10：N 个 key 一次性写入，把 N 次 fsync 合并为 1 次
    auto *db = Database::instance();
    const bool inTx = db->transaction();

    bool ok = true;
    for (auto it = values.begin(); it != values.end(); ++it) {
        if (!setValue(it.key(), it.value())) {
            ok = false;
            break;
        }
    }

    if (inTx) {
        if (ok) ok = db->commit();
        else    db->rollback();
    }
    return ok;
}

QList<QPair<QString, QString>> SystemConfigRepo::findByCategory(const QString &category) const
{
    QList<QPair<QString, QString>> result;
    auto q = Database::instance()->prepare(
        "SELECT description, value FROM system_config "
        "WHERE category=? ORDER BY sort_order, key");
    q.addBindValue(category);
    if (!q.exec()) return result;
    while (q.next()) {
        result.append(qMakePair(q.value(0).toString(), q.value(1).toString()));
    }
    return result;
}
