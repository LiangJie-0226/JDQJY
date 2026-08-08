#ifndef SESSIONREPO_H
#define SESSIONREPO_H

#include <QList>
#include <QObject>
#include <QDateTime>

class TestSession;

/**
 * @file SessionRepo.h
 * @brief 测试会话（TestSession）数据访问对象（Repository）。
 *
 * 提供测试会话的完整持久化操作，包括插入、更新、删除、按 ID 获取、
 * 按 DUT 序列号查询历史记录以及查询最近的测试会话列表。
 */
class SessionRepo
{
public:
    /**
     * @brief 将 TestSession 对象插入 test_session 表。
     * @param session TestSession 实例指针，插入成功后其 id 字段会被更新。
     * @return 插入成功返回 true，否则返回 false。
     */
    static bool insert(TestSession *session);

    /**
     * @brief 更新 test_session 表中已有记录。
     * @param session 包含最新字段值及有效 id 的 TestSession 实例指针。
     * @return 更新成功返回 true，否则返回 false。
     */
    static bool update(TestSession *session);

    /**
     * @brief 按 ID 删除测试会话记录。
     * @param id 测试会话主键 ID。
     * @return 删除成功返回 true，否则返回 false。
     */
    static bool remove(int id);

    /**
     * @brief 按 ID 查询单个测试会话。
     * @param id 测试会话主键 ID。
     * @param parent 用于设置 TestSession 对象父对象的 QObject 指针（可选）。
     * @return 查询到的 TestSession 对象指针；若不存在或失败则返回 nullptr。
     */
    static TestSession *getById(int id, QObject *parent = nullptr);

    /**
     * @brief 按 DUT 序列号查询历史测试会话（按开始时间降序）。
     * @param dutSn DUT（被测器件）序列号。
     * @param parent 用于设置 TestSession 对象父对象的 QObject 指针（可选）。
     * @return TestSession 对象指针列表；若无记录则返回空列表。
     */
    static QList<TestSession *> queryByDutSn(const QString &dutSn, QObject *parent = nullptr);

    /**
     * @brief 查询最近的测试会话列表。
     * @param limit 返回记录数量上限，默认 100 条。
     * @param parent 用于设置 TestSession 对象父对象的 QObject 指针（可选）。
     * @return TestSession 对象指针列表；按开始时间降序排列。
     */
    static QList<TestSession *> queryRecent(int limit = 100, QObject *parent = nullptr);

    /**
     * @brief 历史记录页面专用筛选 + 分页查询。
     * @param dutSn   按 DUT 序列号模糊匹配（空字符串忽略）
     * @param dutLot  按批次号模糊匹配（空字符串忽略）
     * @param from    起始时间（无效则忽略）
     * @param to      结束时间（无效则忽略）
     * @param result  "PASS" / "FAIL" / 空字符串=全部
     * @param offset  分页偏移（0 基）
     * @param limit   每页数量
     * @param parent  父对象
     * @return 当前页的会话列表（按开始时间降序）
     */
    static QList<TestSession *> search(const QString &dutSn, const QString &dutLot,
                                       const QDateTime &from, const QDateTime &to,
                                       const QString &result,
                                       int offset, int limit, QObject *parent = nullptr);

    /// 与 search 同条件下的总记录数（用于分页栏）
    static int countSearch(const QString &dutSn, const QString &dutLot,
                           const QDateTime &from, const QDateTime &to,
                           const QString &result);
};

#endif // SESSIONREPO_H
