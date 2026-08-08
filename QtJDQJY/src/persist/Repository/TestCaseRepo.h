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
    /// 插入新案例，成功后回写自增 id 与时间戳
    static bool insert(TestCase *tc);

    /// 全字段更新（id 必须有效）
    static bool update(TestCase *tc);

    /// 删除指定 id
    static bool remove(int id);

    /// 取单条；不存在返回 nullptr（含 xml_content 大字段）
    static TestCase *getById(int id, QObject *parent = nullptr);

    /// 单独取 XML 文本（决策 2A：列表查询不带 xml_content，按需查询）
    static QString getXmlContent(int id);

    /// 列表查询：keyword 同时匹配 name/description/scope，按更新时间降序，分页（0 基偏移）
    /// 注意：列表查询不携带 xml_content 大字段，下载/编辑时单独查询
    static QList<TestCase *> list(const QString &keyword, int offset, int limit, QObject *parent = nullptr);

    /// 带过滤器的列表查询：statusFilter=-1 全部，0 禁用，1 启用（不含 xml_content）
    static QList<TestCase *> listFiltered(const QString &keyword, int statusFilter,
        int offset, int limit, QObject *parent = nullptr);

    /// 与 list 同条件下的总记录数
    static int count(const QString &keyword);

    /// 带过滤器的总记录数
    static int countFiltered(const QString &keyword, int statusFilter);

    /// 全部记录（不分页，用于下拉框等）
    static QList<TestCase *> all(QObject *parent = nullptr);

};

#endif // TESTCASEREPO_H
