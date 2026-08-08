#ifndef RESULTREPO_H
#define RESULTREPO_H

#include <QList>
#include <QObject>

class Measurement;

/**
 * @file ResultRepo.h
 * @brief 测试结果（TestResult）数据访问对象（Repository）。
 *
 * 提供测试结果的持久化操作，包括插入新记录、按会话删除记录
 * 以及按会话 ID 查询关联的全部测试数据。
 */
class ResultRepo
{
public:
    /**
     * @brief 将 Measurement 对象插入 test_result 表。
     * @param m Measurement 实例指针，插入成功后其 id 字段会被更新。
     * @return 插入成功返回 true，否则返回 false。
     */
    static bool insert(Measurement *m);

    /**
     * @brief 按会话 ID 删除关联的所有测试结果记录。
     * @param sessionId 测试会话 ID。
     * @return 删除成功返回 true，否则返回 false。
     */
    static bool removeBySession(int sessionId);

    /**
     * @brief 按会话 ID 查询关联的全部测试结果。
     * @param sessionId 测试会话 ID。
     * @param parent 用于设置 Measurement 对象父对象的 QObject 指针（可选）。
     * @return Measurement 对象指针列表；若无记录或执行失败则返回空列表。
     */
    static QList<Measurement *> queryBySession(int sessionId, QObject *parent = nullptr);
};

#endif // RESULTREPO_H
