/**
 * @file TaskMetricService.h
 * @brief 工作台与校验报告共用的任务指标详情读取服务。
 */
#ifndef TASKMETRICSERVICE_H
#define TASKMETRICSERVICE_H

#include "model/MeasureRecord.h"
#include "model/RelayTestProfile.h"

#include <QObject>
#include <QString>
class Database;

/** @brief 一个子任务的只读指标展示快照。 */
struct TaskMetricSnapshot
{
    QString subTaskId;
    QString reportNo;
    QString modelCode;
    QString modelName;
    QString testCaseName;
    QString testCaseVersion;
    QString result;
    int slot = -1;
    int plannedCycleCount = 1;
    int completedCycleCount = 0;
    RelayTestProfile profile;
    QList<RelayMetricRule> modelStandards;   ///< 当前型号指标库阈值，仅用于补充显示。
    QList<RelayMetricRule> defaultStandards; ///< 指标库默认阈值，仅用于补充显示。
    QList<MeasureRecord> records;
    qint64 lastRecordId = 0; ///< 已读取的最大记录主键，用于增量游标。
};

inline const RelayMetricRule *matchingStandard(const QList<RelayMetricRule> &rules, int itemBit,
                                        const QString &channel, const QString &unit, int linkId)
{
    const QString actual = channel.trimmed().toUpper();
    const RelayMetricRule *best = nullptr;
    int bestRank = 0;
    for (const auto &rule : rules) {
        if (rule.itemBit != itemBit || (!rule.hasMin && !rule.hasMax)
            || (!unit.isEmpty() && rule.unit != unit))
            continue;
        const QString configured = rule.channel.trimmed().toUpper();
        const bool contactFamily = itemBit == 5
            && (configured == QStringLiteral("NC") || configured == QStringLiteral("NO"))
            && actual.size() > 2 && actual.startsWith(configured);
        int rank = configured == actual ? 3 : contactFamily ? 2
                 : configured.isEmpty() || configured == QStringLiteral("ALL") ? 1 : 0;
        if (rank > 0 && linkId > 0 && rule.linkId == linkId)
            rank += 3;
        if (rank > bestRank) {
            best = &rule;
            bestRank = rank;
        }
    }
    return best;
}

/** @class TaskMetricService @brief 从持久层组装统一任务指标展示快照。 */
class TaskMetricService final : public QObject
{
    Q_OBJECT
public:
    explicit TaskMetricService(QObject *parent = nullptr);

    /**
     * @brief 读取指定子任务的身份、规则和逐轮测量记录。
     * @param subTaskId 子任务UUID。
     * @param snapshot 输出展示快照。
     * @param error 输出失败原因，可为空。
     * @return 成功读取返回true，否则返回false。
     */
    bool load(const QString &subTaskId,
              TaskMetricSnapshot *snapshot,
              QString *error = nullptr, Database *source = nullptr) const;
    /**
     * @brief 刷新已加载快照的进度与新增记录，终态重新读取完整快照。
     * @param snapshot 已初始化的展示快照，失败时保留原内容。
     * @param error 输出错误说明。
     * @return 成功返回true，否则返回false。
     */
    bool refresh(TaskMetricSnapshot *snapshot, QString *error = nullptr) const;
};

#endif // TASKMETRICSERVICE_H
