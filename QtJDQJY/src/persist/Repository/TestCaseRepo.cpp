/**
* @file TestCaseRepo.cpp
* @brief test_case 表 CRUD 实现。
*
* Author : LiangJie
* Created: 2026-08-08
*/
#include "TestCaseRepo.h"
#include "persist/Database.h"
#include "persist/DaoHelper.h"
#include "model/TestCase.h"

#include <QSqlQuery>
#include <QSqlRecord>
#include <QVariant>
#include <QDateTime>

// ========== 静态行映射辅助函数 ==========

namespace {

/**
 * @brief 把 SELECT 结果的当前行转换为 TestCase；可通过 withXml 选择是否读大字段。
 */
TestCase *testCaseFromRow(const QSqlQuery &q, QObject *parent, bool withXml)
{
    auto *tc = new TestCase(parent);
    tc->setId(q.value("test_case_id").toInt());
    tc->setName(q.value("name").toString());
    tc->setVersion(q.value("version").toString());
    tc->setDescription(q.value("description").toString());
    tc->setScope(q.value("scope").toString());
    tc->setFileName(q.value("file_name").toString());
    if (withXml)
        tc->setXmlContent(q.value("xml_content").toString());
    tc->setStatus(q.value("status").toInt());   // 1=启用，0=禁用
    tc->setCreatedAt(q.value("created_at").toDateTime());
    tc->setUpdatedAt(q.value("updated_at").toDateTime());
    return tc;
}

// likeOf 见 persist/DaoHelper.h
using DaoHelper::likeOf;

} // namespace

// ========== test_case 主表 CRUD ==========

bool TestCaseRepo::insert(TestCase *tc)
{
    if (!tc) return false;
    const QDateTime now = QDateTime::currentDateTime();
    QVariantList binds {
        tc->name(), tc->version(), tc->description(), tc->scope(),
        tc->xmlContent(), tc->fileName(), tc->status(), now, now
    };
    int newId = DaoHelper::execInsert(Database::instance(),
        "INSERT INTO test_case"
        " (name, version, description, scope, xml_content, file_name, status, created_at, updated_at)"
        " VALUES (?,?,?,?,?,?,?,?,?)", binds);
    if (newId < 0) return false;
    tc->setId(newId);
    tc->setCreatedAt(now);
    tc->setUpdatedAt(now);
    return true;
}

bool TestCaseRepo::update(TestCase *tc)
{
    if (!tc || tc->id() < 0) return false;
    const QDateTime now = QDateTime::currentDateTime();
    QVariantList binds {
        tc->name(), tc->version(), tc->description(), tc->scope(),
        tc->xmlContent(), tc->fileName(), tc->status(), now, tc->id()
    };
    bool ok = DaoHelper::execUpdate(Database::instance(),
        "UPDATE test_case SET"
        " name=?, version=?, description=?, scope=?,"
        " xml_content=?, file_name=?, status=?, updated_at=?"
        " WHERE test_case_id=?", binds);
    if (ok) tc->setUpdatedAt(now);
    return ok;
}

bool TestCaseRepo::remove(int id)
{
    return DaoHelper::execUpdate(Database::instance(),
        "DELETE FROM test_case WHERE test_case_id=?", QVariantList{id});
}

TestCase *TestCaseRepo::findById(int id, QObject *parent)
{
    return DaoHelper::queryOne(Database::instance(),
        "SELECT test_case_id, name, version, description, scope, xml_content,"
        " file_name, status, created_at, updated_at"
        " FROM test_case WHERE test_case_id=?",
        QVariantList{id},
        [parent](const QSqlQuery &q) -> TestCase * {
            return testCaseFromRow(q, parent, /*withXml=*/true);
        });
}

/** @brief 单独取 XML 文本（列表查询不带 xml_content 大字段，按需读取）。 */
QString TestCaseRepo::getXmlContent(int id)
{
    return DaoHelper::queryOne(Database::instance(),
        "SELECT xml_content FROM test_case WHERE test_case_id=?",
        QVariantList{id},
        [](const QSqlQuery &q) -> QString {
            return q.value(0).toString();
        });
}

/** @brief 关键字模糊匹配（name/description/scope），按更新时间降序，分页。 */
QList<TestCase *> TestCaseRepo::findPage(const QString &keyword,
                                         int offset, int limit,
                                         QObject *parent)
{
    QList<TestCase *> out;
    auto q = Database::instance()->prepare(R"(
        SELECT test_case_id, name, version, description, scope,
               file_name, status, created_at, updated_at
        FROM test_case
        WHERE name LIKE ? OR description LIKE ? OR scope LIKE ?
        ORDER BY updated_at DESC
        LIMIT ? OFFSET ?
    )");
    const QString kw = likeOf(keyword);
    q.addBindValue(kw);
    q.addBindValue(kw);
    q.addBindValue(kw);
    q.addBindValue(limit);
    q.addBindValue(offset);
    if (!q.exec()) {
        DaoHelper::logQueryError(QStringLiteral("FIND_TEST_CASE_PAGE"), q.lastQuery(), q);
        return out;
    }
    while (q.next())
        out << testCaseFromRow(q, parent, /*withXml=*/false);
    return out;
}

/** @brief 关键字 + status 过滤的分页列表；statusFilter=-1 表示全部。 */
QList<TestCase *> TestCaseRepo::findPageFiltered(const QString &keyword,
                                                 int statusFilter,
                                                 int offset, int limit,
                                                 QObject *parent)
{
    QList<TestCase *> out;
    QString sql = R"(
        SELECT test_case_id, name, version, description, scope,
               file_name, status, created_at, updated_at
        FROM test_case
    )";
    QStringList conds;
    QVariantList binds;
    if (!keyword.isEmpty()) {
        const QString kw = likeOf(keyword);
        conds << "(name LIKE ? OR description LIKE ? OR scope LIKE ?)";
        binds << kw << kw << kw;
    }
    if (statusFilter >= 0) {
        conds << "status = ?";
        binds << statusFilter;
    }
    if (!conds.isEmpty())
        sql += " WHERE " + conds.join(" AND ");
    sql += " ORDER BY updated_at DESC LIMIT ? OFFSET ?";
    binds << limit << offset;

    auto q = Database::instance()->prepare(sql);
    for (const auto &v : binds) q.addBindValue(v);
    if (!q.exec()) {
        DaoHelper::logQueryError(QStringLiteral("FILTER_TEST_CASE_PAGE"), sql, q);
        return out;
    }
    while (q.next())
        out << testCaseFromRow(q, parent, /*withXml=*/false);
    return out;
}

/** @brief findPage() 同条件下的总数。 */
int TestCaseRepo::count(const QString &keyword)
{
    auto q = Database::instance()->prepare(R"(
        SELECT COUNT(*) FROM test_case
        WHERE name LIKE ? OR description LIKE ? OR scope LIKE ?
    )");
    const QString kw = likeOf(keyword);
    q.addBindValue(kw);
    q.addBindValue(kw);
    q.addBindValue(kw);
    if (!q.exec()) {
        DaoHelper::logQueryError(QStringLiteral("COUNT_TEST_CASE"), q.lastQuery(), q);
        return 0;
    }
    if (!q.next())
        return 0;
    return q.value(0).toInt();
}

/** @brief findPageFiltered() 同条件下的总数。 */
int TestCaseRepo::countFiltered(const QString &keyword, int statusFilter)
{
    QString sql = "SELECT COUNT(*) FROM test_case";
    QStringList conds;
    QVariantList binds;
    if (!keyword.isEmpty()) {
        const QString kw = likeOf(keyword);
        conds << "(name LIKE ? OR description LIKE ? OR scope LIKE ?)";
        binds << kw << kw << kw;
    }
    if (statusFilter >= 0) {
        conds << "status = ?";
        binds << statusFilter;
    }
    if (!conds.isEmpty())
        sql += " WHERE " + conds.join(" AND ");

    auto q = Database::instance()->prepare(sql);
    for (const auto &v : binds) q.addBindValue(v);
    if (!q.exec()) {
        DaoHelper::logQueryError(QStringLiteral("COUNT_FILTERED_TEST_CASE"), sql, q);
        return 0;
    }
    if (!q.next())
        return 0;
    return q.value(0).toInt();
}

/** @brief 取全部启用案例（用于下拉框）。 */
QList<TestCase *> TestCaseRepo::findAllEnabled(QObject *parent)
{
    return DaoHelper::queryRows(Database::instance(),
        "SELECT test_case_id, name, version, description, scope,"
        "       file_name, status, created_at, updated_at"
        " FROM test_case"
        " WHERE status=1 ORDER BY name",
        {},
        [parent](const QSqlQuery &q) -> TestCase * {
            return testCaseFromRow(q, parent, /*withXml=*/false);
        });
}
