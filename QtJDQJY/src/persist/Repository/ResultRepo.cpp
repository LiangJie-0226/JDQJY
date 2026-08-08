#include "ResultRepo.h"
#include "persist/Database.h"
#include "model/Measurement.h"
#include <QSqlQuery>

/**
 * @file ResultRepo.cpp
 * @brief ResultRepo 类的实现，封装 test_result 表的增删查操作。
 */

bool ResultRepo::insert(Measurement *m)
{
    auto db = Database::instance();
    // 使用预处理语句防止 SQL 注入，并提高重复执行效率
    QSqlQuery q = db->prepare(R"(
        INSERT INTO test_result
        (session_id, channel, item_type, value, unit, judged, pass, raw_blob)
        VALUES (?,?,?,?,?,?,?,?)
    )");
    // resultId 在此处复用为外键 session_id
    q.addBindValue(m->resultId()); // reused as session_id here for FK
    q.addBindValue(m->channel());
    q.addBindValue(m->itemType());
    q.addBindValue(m->value());
    q.addBindValue(m->unit());
    // 将布尔值转换为 SQLite 的 0/1 整型存储
    q.addBindValue(m->judged() ? 1 : 0);
    q.addBindValue(m->pass() ? 1 : 0);
    q.addBindValue(m->rawBlob());
    if (!q.exec()) return false;
    // 执行成功后，将数据库生成的自增主键写回对象
    m->setId(q.lastInsertId().toInt());
    return true;
}

bool ResultRepo::removeBySession(int sessionId)
{
    auto db = Database::instance();
    QSqlQuery q = db->prepare("DELETE FROM test_result WHERE session_id=?");
    q.addBindValue(sessionId);
    return q.exec();
}

QList<Measurement *> ResultRepo::queryBySession(int sessionId, QObject *parent)
{
    QList<Measurement *> list;
    auto db = Database::instance();
    QSqlQuery q = db->prepare("SELECT * FROM test_result WHERE session_id=?");
    q.addBindValue(sessionId);
    if (!q.exec()) return list;
    // 逐行遍历结果集，将数据库记录转换为 Measurement 业务对象
    while (q.next()) {
        Measurement *m = new Measurement(parent);
        m->setId(q.value("id").toInt());
        m->setResultId(q.value("session_id").toInt());
        m->setChannel(q.value("channel").toInt());
        m->setItemType(q.value("item_type").toInt());
        m->setValue(q.value("value").toDouble());
        m->setUnit(q.value("unit").toString());
        // 将整型 0/1 还原为布尔值
        m->setJudged(q.value("judged").toInt() != 0);
        m->setPass(q.value("pass").toInt() != 0);
        m->setRawBlob(q.value("raw_blob").toByteArray());
        list.append(m);
    }
    return list;
}
