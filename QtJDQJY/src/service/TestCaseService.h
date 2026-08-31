/**
 * @file TestCaseService.h
 * @brief 测试案例业务服务。
 *
 * 在 TestCaseRepo 之上做一层薄封装，给 TestCaseView 提供分页查询与变更通知。
 */
#ifndef TESTCASESERVICE_H
#define TESTCASESERVICE_H

#include <QObject>
#include <QList>
#include <QString>
#include <QStringList>

class TestCase;

/**
 * @brief 测试案例业务服务。
 *
 * 封装 TestCaseRepo 的 CRUD、分页搜索与 XML 导出，
 * 增删改成功后发射 testCasesChanged 通知 UI 刷新。
 */
class TestCaseService : public QObject
{
    Q_OBJECT
public:
    explicit TestCaseService(QObject *parent = nullptr);

    /** @brief 新增案例。 */
    bool addTestCase(TestCase *tc);
    /** @brief 更新案例。 */
    bool updateTestCase(TestCase *tc);
    /** @brief 删除指定主键的案例。 */
    bool deleteTestCase(int id);
    /** @brief 按主键查询单条案例。 */
    TestCase *getTestCase(int id, QObject *parent = nullptr);

    /**
     * @brief 单独取 xml_content（决策 2A：列表不带 xml_content，下载时按需查询）。
     * @param id 案例主键。
     * @return XML 配置字符串。
     */
    QString getXmlContent(int id);
    /** @brief 查询案例当前关联的型号编码。 */
    QStringList linkedTemplateCodes(int id) const;

    /**
     * @brief 带过滤器的分页查询。
     * @param keyword      搜索关键词。
     * @param statusFilter 状态过滤：-1 全部，0 禁用，1 启用。
     * @param page         页码（1 基）。
     * @param pageSize     每页条数。
     * @param parent       返回对象所有者。
     * @return 案例列表。
     */
    QList<TestCase *> pageFiltered(const QString &keyword, int statusFilter,
        int page, int pageSize, QObject *parent = nullptr);
    /**
     * @brief 同条件下的总记录数。
     * @param keyword      搜索关键词。
     * @param statusFilter 状态过滤。
     * @return 记录总数。
     */
    int totalCountFiltered(const QString &keyword, int statusFilter);

signals:
    /** @brief 案例被增删改后发出，供 UI 主动刷新。 */
    void testCasesChanged();
};

#endif // TESTCASESERVICE_H
