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

class TestCase;

class TestCaseService : public QObject
{
    Q_OBJECT
public:
    explicit TestCaseService(QObject *parent = nullptr);

    // CRUD（直接转发到 Repo）
    bool addTestCase(TestCase *tc);
    bool updateTestCase(TestCase *tc);
    bool deleteTestCase(int id);
    TestCase *getTestCase(int id, QObject *parent = nullptr);

    /// 单独取 xml_content（决策 2A：列表不带 xml_content，下载时按需查询）
    QString getXmlContent(int id);

    // 分页查询：keyword 同时匹配 name/description/scope；page 从 1 开始
    QList<TestCase *> page(const QString &keyword, int page, int pageSize, QObject *parent = nullptr);
    int totalCount(const QString &keyword);

    // 带过滤器的分页查询：statusFilter=-1 全部，0 禁用，1 启用
    QList<TestCase *> pageFiltered(const QString &keyword, int statusFilter,
        int page, int pageSize, QObject *parent = nullptr);
    int totalCountFiltered(const QString &keyword, int statusFilter);

signals:
    /// 案例被增删改后发出，供 UI 主动刷新
    void testCasesChanged();
};

#endif // TESTCASESERVICE_H
