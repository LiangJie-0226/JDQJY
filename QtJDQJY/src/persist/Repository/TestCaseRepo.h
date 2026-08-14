/**
 * @file TestCaseRepo.h
 * @brief test_case 表数据访问对象。
 *
 * 提供测试案例 CRUD 与分页/搜索查询。所有方法均为静态，直接调 Database 单例。
 * 返回的对象指针由调用方负责 delete。
 */
#ifndef TESTCASEREPO_H
#define TESTCASEREPO_H

#include <QList>
#include <QString>

class TestCase;
class QObject;

/**
 * @brief 测试案例数据访问对象。
 *
 * 提供 test_case 表 CRUD 与分页/搜索查询；列表查询不含 xml_content 大字段，
 * 需要时通过 getXmlContent() 单独获取。所有方法均为静态。
 */
class TestCaseRepo
{
public:
    /**
     * @brief 插入新案例，成功后回写自增 id 与时间戳。
     * @param tc 预填充的 TestCase 对象。
     * @return 插入成功返回 true。
     */
    static bool insert(TestCase *tc);

    /**
     * @brief 全字段更新（id 必须有效）。
     * @param tc 包含更新后字段的 TestCase 对象。
     * @return 更新成功影响行时返回 true。
     */
    static bool update(TestCase *tc);

    /**
     * @brief 删除指定 id 的案例。
     * @param id 案例主键。
     * @return 删除成功返回 true。
     */
    static bool remove(int id);

    /**
     * @brief 取单条案例（含 xml_content 大字段）。
     * @param id      案例主键。
     * @param parent  返回对象的所有者。
     * @return 案例对象指针；不存在返回 nullptr。
     */
    static TestCase *findById(int id, QObject *parent = nullptr);

    /**
     * @brief 单独取 XML 文本（决策 2A：列表查询不带 xml_content，按需查询）。
     * @param id 案例主键。
     * @return XML 配置字符串。
     */
    static QString getXmlContent(int id);

    /**
     * @brief 列表查询：keyword 同时匹配 name/description/scope，按更新时间降序，分页（0 基偏移）。
     * @param keyword  搜索关键词。
     * @param offset   分页偏移（0 基）。
     * @param limit    每页条数。
     * @param parent   返回对象的所有者。
     * @return 案例列表（不含 xml_content 大字段）。
     */
    static QList<TestCase *> findPage(
        const QString &keyword, int offset, int limit, QObject *parent = nullptr);

    /**
     * @brief 带过滤器的列表查询：statusFilter=-1 全部，0 禁用，1 启用（不含 xml_content）。
     * @param keyword      搜索关键词。
     * @param statusFilter 状态过滤（-1=全部，0=禁用，1=启用）。
     * @param offset       分页偏移（0 基）。
     * @param limit        每页条数。
     * @param parent       返回对象的所有者。
     * @return 案例列表。
     */
    static QList<TestCase *> findPageFiltered(const QString &keyword, int statusFilter,
        int offset, int limit, QObject *parent = nullptr);

    /**
     * @brief 与 findPage() 同条件下的总记录数。
     * @param keyword 搜索关键词。
     * @return 记录总数。
     */
    static int count(const QString &keyword);

    /**
     * @brief 带过滤器的总记录数。
     * @param keyword      搜索关键词。
     * @param statusFilter 状态过滤。
     * @return 记录总数。
     */
    static int countFiltered(const QString &keyword, int statusFilter);

    /**
     * @brief 全部记录（不分页，用于下拉框等）。
     * @param parent 返回对象的所有者。
     * @return 案例列表。
     */
    static QList<TestCase *> findAllEnabled(QObject *parent = nullptr);
};

#endif // TESTCASEREPO_H
