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
    QList<MeasureRecord> records;
};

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
              QString *error = nullptr) const;
};

#endif // TASKMETRICSERVICE_H
