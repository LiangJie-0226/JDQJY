/**
 * @file TestCaseRepo.cpp
 * @brief TestCaseRepo 实现：CRUD + 分页/过滤查询。
 */
#include "TestCaseRepo.h"
#include "persist/Database.h"
#include "model/TestCase.h"

#include <QSqlQuery>
#include <QSqlRecord>
#include <QVariant>
#include <QDateTime>

/// 把 QSqlQuery 当前行映射为 TestCase 对象（私有辅助）。
/// withXml=false 表示当前 SELECT 未携带 xml_content 列（列表查询场景）。
static TestCase *fromRow(QSqlQuery &q, QObject *parent, bool withXml = true)
{
    auto *tc = new TestCase(parent);
    tc->setId(q.value("test_case_id").toInt());
    tc->setName(q.value("name").toString());
    tc->setVersion(q.value("version").toString());
    tc->setDescription(q.value("description").toString());
    tc->setScope(q.value("scope").toString());
    if (withXml)
        tc->setXmlContent(q.value("xml_content").toString());
    tc->setFileName(q.value("file_name").toString());
    tc->setStatus(q.value("status").toInt());
    tc->setCreatedAt(q.value("created_at").toDateTime());
    tc->setUpdatedAt(q.value("updated_at").toDateTime());
    return tc;
}

bool TestCaseRepo::insert(TestCase *tc)
{
    if (!tc) return false;
    QDateTime now = QDateTime::currentDateTime();
    auto q = Database::instance()->prepare(R"(
        INSERT INTO test_case
        (name, version, description, scope, xml_content, file_name, status, created_at, updated_at)
        VALUES (?,?,?,?,?,?,?,?,?)
    )");
    q.addBindValue(tc->name());
    q.addBindValue(tc->version());
    q.addBindValue(tc->description());
    q.addBindValue(tc->scope());
    q.addBindValue(tc->xmlContent());
    q.addBindValue(tc->fileName());
    q.addBindValue(tc->status());
    q.addBindValue(now);
    q.addBindValue(now);
    if (!q.exec()) return false;
    tc->setId(q.lastInsertId().toInt());
    tc->setCreatedAt(now);
    tc->setUpdatedAt(now);
    return true;
}

bool TestCaseRepo::update(TestCase *tc)
{
    if (!tc || tc->id() < 0) return false;
    QDateTime now = QDateTime::currentDateTime();
    auto q = Database::instance()->prepare(R"(
        UPDATE test_case SET
            name=?, version=?, description=?, scope=?,
            xml_content=?, file_name=?, status=?, updated_at=?
        WHERE test_case_id=?
    )");
    q.addBindValue(tc->name());
    q.addBindValue(tc->version());
    q.addBindValue(tc->description());
    q.addBindValue(tc->scope());
    q.addBindValue(tc->xmlContent());
    q.addBindValue(tc->fileName());
    q.addBindValue(tc->status());
    q.addBindValue(now);
    q.addBindValue(tc->id());
    if (!q.exec()) return false;
    tc->setUpdatedAt(now);
    return true;
}

bool TestCaseRepo::remove(int id)
{
    auto q = Database::instance()->prepare("DELETE FROM test_case WHERE test_case_id=?");
    q.addBindValue(id);
    return q.exec();
}

TestCase *TestCaseRepo::getById(int id, QObject *parent)
{
    auto q = Database::instance()->prepare("SELECT * FROM test_case WHERE test_case_id=?");
    q.addBindValue(id);
    if (!q.exec() || !q.next()) return nullptr;
    return fromRow(q, parent, /*withXml=*/true);
}

QString TestCaseRepo::getXmlContent(int id)
{
    auto q = Database::instance()->prepare(
        "SELECT xml_content FROM test_case WHERE test_case_id=?");
    q.addBindValue(id);
    if (!q.exec() || !q.next()) return {};
    return q.value(0).toString();
}

QList<TestCase *> TestCaseRepo::list(const QString &keyword, int offset, int limit, QObject *parent)
{
    return listFiltered(keyword, -1, offset, limit, parent);
}

QList<TestCase *> TestCaseRepo::listFiltered(
    const QString &keyword, int statusFilter,
    int offset, int limit, QObject *parent)
{
    QList<TestCase *> out;
    QStringList conds;
    if (!keyword.isEmpty())
        conds << "(name LIKE ? OR description LIKE ? OR scope LIKE ?)";
    if (statusFilter == 0 || statusFilter == 1)
        conds << "status=?";

    // 决策 2A：列表查询不带 xml_content 大字段（避免每条几十 KB 的 IO 浪费）
    QString sql =
        "SELECT test_case_id, name, version, description, scope, "
        "       file_name, status, created_at, updated_at "
        "FROM test_case";
    if (!conds.isEmpty()) sql += " WHERE " + conds.join(" AND ");
    sql += " ORDER BY created_at DESC LIMIT ? OFFSET ?";

    auto q = Database::instance()->prepare(sql);
    if (!keyword.isEmpty()) {
        const QString pat = "%" + keyword + "%";
        q.addBindValue(pat); q.addBindValue(pat); q.addBindValue(pat);
    }
    if (statusFilter == 0 || statusFilter == 1)
        q.addBindValue(statusFilter);
    q.addBindValue(limit);
    q.addBindValue(offset);
    if (!q.exec()) return out;
    while (q.next()) out << fromRow(q, parent, /*withXml=*/false);
    return out;
}

int TestCaseRepo::count(const QString &keyword)
{
    return countFiltered(keyword, -1);
}

int TestCaseRepo::countFiltered(const QString &keyword, int statusFilter)
{
    QStringList conds;
    if (!keyword.isEmpty())
        conds << "(name LIKE ? OR description LIKE ? OR scope LIKE ?)";
    if (statusFilter == 0 || statusFilter == 1)
        conds << "status=?";

    QString sql = "SELECT COUNT(*) FROM test_case";
    if (!conds.isEmpty()) sql += " WHERE " + conds.join(" AND ");

    auto q = Database::instance()->prepare(sql);
    if (!keyword.isEmpty()) {
        const QString pat = "%" + keyword + "%";
        q.addBindValue(pat); q.addBindValue(pat); q.addBindValue(pat);
    }
    if (statusFilter == 0 || statusFilter == 1)
        q.addBindValue(statusFilter);
    if (!q.exec() || !q.next()) return 0;
    return q.value(0).toInt();
}

QList<TestCase *> TestCaseRepo::all(QObject *parent)
{
    return list(QString(), 0, 1000, parent);
}
