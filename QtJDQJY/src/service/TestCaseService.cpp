/**
 * @file TestCaseService.cpp
 * @brief TestCaseService 实现：薄包装 TestCaseRepo + 变更通知。
 */
#include "TestCaseService.h"
#include "persist/Repository/TestCaseRepo.h"
#include "model/TestCase.h"

TestCaseService::TestCaseService(QObject *parent)
    : QObject(parent) {}

bool TestCaseService::addTestCase(TestCase *tc)
{
    bool ok = TestCaseRepo::insert(tc);
    if (ok) emit testCasesChanged();
    return ok;
}

bool TestCaseService::updateTestCase(TestCase *tc)
{
    bool ok = TestCaseRepo::update(tc);
    if (ok) emit testCasesChanged();
    return ok;
}

bool TestCaseService::deleteTestCase(int id)
{
    bool ok = TestCaseRepo::remove(id);
    if (ok) emit testCasesChanged();
    return ok;
}

TestCase *TestCaseService::getTestCase(int id, QObject *parent)
{
    return TestCaseRepo::getById(id, parent);
}

QString TestCaseService::getXmlContent(int id)
{
    return TestCaseRepo::getXmlContent(id);
}

QList<TestCase *> TestCaseService::page(const QString &keyword, int page, int pageSize, QObject *parent)
{
    if (page < 1) page = 1;
    int offset = (page - 1) * pageSize;
    return TestCaseRepo::list(keyword, offset, pageSize, parent);
}

int TestCaseService::totalCount(const QString &keyword)
{
    return TestCaseRepo::count(keyword);
}

QList<TestCase *> TestCaseService::pageFiltered(
    const QString &keyword, int statusFilter,
    int page, int pageSize, QObject *parent)
{
    if (page < 1) page = 1;
    int offset = (page - 1) * pageSize;
    return TestCaseRepo::listFiltered(keyword, statusFilter, offset, pageSize, parent);
}

int TestCaseService::totalCountFiltered(const QString &keyword, int statusFilter)
{
    return TestCaseRepo::countFiltered(keyword, statusFilter);
}
