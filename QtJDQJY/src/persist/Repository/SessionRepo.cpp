#include "SessionRepo.h"
#include "persist/Database.h"
#include "model/TestSession.h"
#include <QSqlQuery>
#include <QSqlRecord>
#include <QVariant>

/**
 * @file SessionRepo.cpp
 * @brief SessionRepo 类的实现，封装 test_session 表的增删改查操作。
 */

bool SessionRepo::insert(TestSession *session)
{
    auto db = Database::instance();
    // 使用预处理语句插入会话记录，避免 SQL 注入
    QSqlQuery q = db->prepare(R"(
        INSERT INTO test_session
        (device_id, template_id, operator_id, dut_sn, dut_lot, started_at, finished_at,
         overall_result, ambient_temp, ambient_humidity, notes)
        VALUES (?,?,?,?,?,?,?,?,?,?,?)
    )");
    q.addBindValue(session->deviceId());
    q.addBindValue(session->templateId());
    q.addBindValue(session->operatorId());
    q.addBindValue(session->dutSn());
    q.addBindValue(session->dutLot());
    q.addBindValue(session->startedAt());
    q.addBindValue(session->finishedAt());
    q.addBindValue(session->overallResult());
    q.addBindValue(session->ambientTemp());
    q.addBindValue(session->ambientHumidity());
    q.addBindValue(session->notes());
    if (!q.exec()) return false;
    // 将数据库生成的自增主键写回对象，供后续外键关联使用
    session->setId(q.lastInsertId().toInt());
    return true;
}

bool SessionRepo::update(TestSession *session)
{
    auto db = Database::instance();
    // 按 id 更新会话记录，所有字段均参与更新
    QSqlQuery q = db->prepare(R"(
        UPDATE test_session SET
        device_id=?, template_id=?, operator_id=?, dut_sn=?, dut_lot=?,
        started_at=?, finished_at=?, overall_result=?, ambient_temp=?,
        ambient_humidity=?, notes=?
        WHERE id=?
    )");
    q.addBindValue(session->deviceId());
    q.addBindValue(session->templateId());
    q.addBindValue(session->operatorId());
    q.addBindValue(session->dutSn());
    q.addBindValue(session->dutLot());
    q.addBindValue(session->startedAt());
    q.addBindValue(session->finishedAt());
    q.addBindValue(session->overallResult());
    q.addBindValue(session->ambientTemp());
    q.addBindValue(session->ambientHumidity());
    q.addBindValue(session->notes());
    // WHERE 条件绑定 id，确保仅更新目标记录
    q.addBindValue(session->id());
    return q.exec();
}

bool SessionRepo::remove(int id)
{
    auto db = Database::instance();
    QSqlQuery q = db->prepare("DELETE FROM test_session WHERE id=?");
    q.addBindValue(id);
    return q.exec();
}

TestSession *SessionRepo::getById(int id, QObject *parent)
{
    auto db = Database::instance();
    QSqlQuery q = db->prepare("SELECT * FROM test_session WHERE id=?");
    q.addBindValue(id);
    // 执行失败或结果集为空时返回 nullptr
    if (!q.exec() || !q.next()) return nullptr;

    // 将查询结果映射为 TestSession 业务对象
    TestSession *s = new TestSession(parent);
    s->setId(q.value("id").toInt());
    s->setDeviceId(q.value("device_id").toInt());
    s->setTemplateId(q.value("template_id").toInt());
    s->setOperatorId(q.value("operator_id").toInt());
    s->setDutSn(q.value("dut_sn").toString());
    s->setDutLot(q.value("dut_lot").toString());
    s->setStartedAt(q.value("started_at").toDateTime());
    s->setFinishedAt(q.value("finished_at").toDateTime());
    s->setOverallResult(q.value("overall_result").toString());
    s->setAmbientTemp(q.value("ambient_temp").toDouble());
    s->setAmbientHumidity(q.value("ambient_humidity").toDouble());
    s->setNotes(q.value("notes").toString());
    return s;
}

QList<TestSession *> SessionRepo::queryByDutSn(const QString &dutSn, QObject *parent)
{
    QList<TestSession *> list;
    auto db = Database::instance();
    // 按 dut_sn 精确匹配，并按开始时间降序排列，最新记录在前
    QSqlQuery q = db->prepare("SELECT * FROM test_session WHERE dut_sn=? ORDER BY started_at DESC");
    q.addBindValue(dutSn);
    if (!q.exec()) return list;
    while (q.next()) {
        // 复用 getById 将单条记录转换为对象，简化代码并保证字段映射一致
        TestSession *s = getById(q.value("id").toInt(), parent);
        if (s) list.append(s);
    }
    return list;
}

QList<TestSession *> SessionRepo::queryRecent(int limit, QObject *parent)
{
    QList<TestSession *> list;
    auto db = Database::instance();
    // 仅查询 id 并按开始时间降序分页，减少单次传输数据量
    QSqlQuery q = db->prepare("SELECT id FROM test_session ORDER BY started_at DESC LIMIT ?");
    q.addBindValue(limit);
    if (!q.exec()) return list;
    while (q.next()) {
        // 通过 id 复用 getById 加载完整会话数据
        TestSession *s = getById(q.value("id").toInt(), parent);
        if (s) list.append(s);
    }
    return list;
}

// 构建动态 WHERE 子句（带绑定值列表），供 search/countSearch 复用
static QString buildSearchWhere(const QString &dutSn, const QString &dutLot,
                                const QDateTime &from, const QDateTime &to,
                                const QString &result, QVariantList &binds)
{
    QStringList parts;
    if (!dutSn.isEmpty())  { parts << "dut_sn LIKE ?";   binds << "%" + dutSn  + "%"; }
    if (!dutLot.isEmpty()) { parts << "dut_lot LIKE ?";  binds << "%" + dutLot + "%"; }
    if (from.isValid())    { parts << "started_at >= ?"; binds << from; }
    if (to.isValid())      { parts << "started_at <= ?"; binds << to; }
    if (!result.isEmpty()) { parts << "overall_result = ?"; binds << result; }
    return parts.isEmpty() ? QString() : (" WHERE " + parts.join(" AND "));
}

QList<TestSession *> SessionRepo::search(const QString &dutSn, const QString &dutLot,
                                         const QDateTime &from, const QDateTime &to,
                                         const QString &result,
                                         int offset, int limit, QObject *parent)
{
    QList<TestSession *> list;
    QVariantList binds;
    QString sql = "SELECT id FROM test_session" + buildSearchWhere(dutSn, dutLot, from, to, result, binds)
                  + " ORDER BY started_at DESC LIMIT ? OFFSET ?";
    auto q = Database::instance()->prepare(sql);
    for (const auto &b : binds) q.addBindValue(b);
    q.addBindValue(limit);
    q.addBindValue(offset);
    if (!q.exec()) return list;
    while (q.next()) {
        TestSession *s = getById(q.value("id").toInt(), parent);
        if (s) list.append(s);
    }
    return list;
}

int SessionRepo::countSearch(const QString &dutSn, const QString &dutLot,
                             const QDateTime &from, const QDateTime &to,
                             const QString &result)
{
    QVariantList binds;
    QString sql = "SELECT COUNT(*) FROM test_session" + buildSearchWhere(dutSn, dutLot, from, to, result, binds);
    auto q = Database::instance()->prepare(sql);
    for (const auto &b : binds) q.addBindValue(b);
    if (!q.exec() || !q.next()) return 0;
    return q.value(0).toInt();
}
