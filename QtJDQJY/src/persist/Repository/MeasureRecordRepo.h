/**
 * @file MeasureRecordRepo.h
 * @brief measure_record测量结果仓储接口。
 */
#ifndef MEASURERECORDREPO_H
#define MEASURERECORDREPO_H

#include <QList>
#include <QString>

class MeasureRecord;

/** @brief 负责单项指标记录的插入、批量写入与追溯查询。 */
class MeasureRecordRepo final
{
public:
    /**
     * @brief 插入一条测量记录并回写自增主键。
     * @param record 待保存记录，不接管对象所有权。
     * @return 成功返回true，否则返回false。
     */
    static bool insert(MeasureRecord *record);

    /**
     * @brief 在一个事务中批量插入测量记录。
     * @param records 待保存记录指针列表；任一项失败则整体回滚。
     * @return 全部写入并提交成功返回true。
     */
    static bool insertBatch(const QList<MeasureRecord *> &records);

    /**
     * @brief 按主键读取一条测量记录。
     * @param id measure_record自增主键。
     * @param output 输出对象，不接管所有权。
     * @return 查到并成功填充返回true。
     */
    static bool findById(qint64 id, MeasureRecord *output);

    /**
     * @brief 查询指定子任务的全部测量记录。
     * @param subTaskId 子任务UUID。
     * @return 按轮次、指标位、通道排序的值对象列表。
     */
    static QList<MeasureRecord> findBySubTask(const QString &subTaskId);

    /**
     * @brief 查询指定工位的全部测量记录主键。
     * @param slot 零基工位编号。
     * @return 按主键升序排列的记录ID列表。
     */
    static QList<qint64> idsBySlot(int slot);

private:
    MeasureRecordRepo() = delete;
};

#endif // MEASURERECORDREPO_H
