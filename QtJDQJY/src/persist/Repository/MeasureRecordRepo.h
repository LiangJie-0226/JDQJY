/**
 * @file MeasureRecordRepo.h
 * @brief measure_record测量结果仓储接口。
 */
#ifndef MEASURERECORDREPO_H
#define MEASURERECORDREPO_H

#include <QHash>
#include <QList>
#include <QString>
class Database;

class MeasureRecord;

/** @brief 最终判定用的一条汇总：某轮某规则下的记录数、去重通道数和是否全部通过。 */
struct MeasureCycleSummary
{
    int count = 0;            ///< 记录条数。
    int channelCount = 0;    ///< 去重后的通道数，不含空通道和 ALL。
    bool passed = true;      ///< 记录全部有效且判定为 PASS 时为 true。
};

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
    static bool insertBatch(const QList<MeasureRecord *> &records, Database *source = nullptr);

    /** @brief 幂等提交连续日志片段；记录与提交水位在同一事务内保存。 */
    static bool insertRecoverableBatch(const QList<MeasureRecord *> &records,
        const QString &journalId, qint64 firstSequence, Database *source, QString *error);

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
    static QList<MeasureRecord> findBySubTask(const QString &subTaskId, Database *source = nullptr);

    /**
     * @brief 在数据库内按轮次和规则主键汇总一个子任务的测量记录，不物化记录行。
     *
     * 结果与遍历 findBySubTask 逐条统计等价，供任务收尾判定使用。
     * @param subTaskId 子任务UUID。
     * @param source 可选的独立数据库连接；为空时使用主连接。
     * @return 外层键为轮次，内层键为 template_link_id。
     */
    static QHash<int, QHash<int, MeasureCycleSummary>> summarizeBySubTask(
        const QString &subTaskId, Database *source = nullptr, bool *ok = nullptr);
    /**
     * @brief 读取指定主键之后新增的测量记录。
     * @param subTaskId 子任务编号。
     * @param afterId 已加载的最大主键。
     * @param records 输出新增记录，按主键升序。
     * @return 查询成功返回true，失败返回false。
     */
    static bool findAfter(const QString &subTaskId, qint64 afterId,
                          QList<MeasureRecord> *records);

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
