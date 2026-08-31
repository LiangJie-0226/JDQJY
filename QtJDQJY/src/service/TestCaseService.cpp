/**
 * @file TestCaseService.cpp
 * @brief TestCaseService 实现：薄包装 TestCaseRepo + 变更通知。
 */
#include "TestCaseService.h"
#include "persist/Repository/TestCaseRepo.h"
#include "persist/Repository/TemplateCaseLinkRepo.h"
#include "model/TestCase.h"

TestCaseService::TestCaseService(QObject *parent)
    : QObject(parent) {}

/**
 * @brief 新增测试案例，成功后 emit testCasesChanged()。
 * @param tc TestCase 对象指针。
 * @return 插入成功返回 true。
 */
bool TestCaseService::addTestCase(TestCase *tc)
{
    bool ok = TestCaseRepo::insert(tc);
    if (ok) emit testCasesChanged();
    return ok;
}

/**
 * @brief 更新已有案例，成功后 emit testCasesChanged()。
 * @param tc TestCase 对象指针。
 * @return 更新成功返回 true。
 */
bool TestCaseService::updateTestCase(TestCase *tc)
{
    bool ok = TestCaseRepo::update(tc);
    if (ok) emit testCasesChanged();
    return ok;
}

/**
 * @brief 按主键删除案例，成功后 emit testCasesChanged()。
 * @param id test_case_id。
 * @return 删除成功返回 true。
 */
bool TestCaseService::deleteTestCase(int id)
{
    bool ok = TestCaseRepo::remove(id);
    if (ok) emit testCasesChanged();
    return ok;
}

/**
 * @brief 按主键查询单条测试案例（含 xml_content 大字段）。
 * @param id     test_case_id。
 * @param parent QObject 父对象。
 * @return 查到时返回 TestCase；未查到返回 nullptr。
 */
TestCase *TestCaseService::getTestCase(int id, QObject *parent)
{
    return TestCaseRepo::findById(id, parent);
}

/**
 * @brief 仅查询案例的 xml_content 大字段（用于详情/编辑页）。
 * @param id test_case_id。
 * @return XML 字符串，未命中返回空。
 */
QString TestCaseService::getXmlContent(int id)
{
    return TestCaseRepo::getXmlContent(id);
}

QStringList TestCaseService::linkedTemplateCodes(int id) const
{
    return TemplateCaseLinkRepo::findTemplateCodesForCase(id);
}

/**
 * @brief 多条件过滤 + 分页查询案例列表（不含 xml_content 以避免大字段 IO）。
 * @param keyword      关键词模糊匹配。
 * @param statusFilter 状态过滤（0=禁用,1=启用,-1=全部）。
 * @param page         页码（1基）。
 * @param pageSize     每页记录数。
 * @param parent       QObject 父对象。
 * @return TestCase 列表。
 */
QList<TestCase *> TestCaseService::pageFiltered(
    const QString &keyword, int statusFilter,
    int page, int pageSize, QObject *parent)
{
    if (page < 1) page = 1;
    int offset = (page - 1) * pageSize;
    return TestCaseRepo::findPageFiltered(
        keyword, statusFilter, offset, pageSize, parent);
}

/**
 * @brief 统计多条件过滤下的案例总数。
 * @param keyword      关键词过滤。
 * @param statusFilter 状态过滤。
 * @return 匹配的记录总数。
 */
int TestCaseService::totalCountFiltered(const QString &keyword, int statusFilter)
{
    return TestCaseRepo::countFiltered(keyword, statusFilter);
}
