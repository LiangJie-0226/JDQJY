/**
 * @file CalibTask.h
 * @brief 批次级校验任务值对象。
 */
#ifndef CALIBTASK_H
#define CALIBTASK_H

#include <QDateTime>
#include <QString>

/**
 * @brief 表示一次批次级继电器校验任务。
 *
 * CalibTask 是纯数据对象，不依赖 QObject，适合在服务层与持久层之间按值传递。
 * 子任务 SubTask 必须引用一个已经落库的 CalibTask 主键。
 */
class CalibTask
{
public:
    /** @brief 返回批次任务UUID主键。 */
    const QString &id() const { return m_id; }
    /** @brief 设置批次任务UUID主键。 @param value UUID字符串。 */
    void setId(const QString &value) { m_id = value; }

    /** @brief 返回面向用户显示的唯一任务编号。 */
    const QString &taskNo() const { return m_taskNo; }
    /** @brief 设置面向用户显示的唯一任务编号。 @param value 任务编号。 */
    void setTaskNo(const QString &value) { m_taskNo = value; }

    /** @brief 返回关联的继电器型号主键；-1表示尚未关联。 */
    int relayTemplateId() const { return m_relayTemplateId; }
    /** @brief 设置关联的继电器型号主键。 @param value 型号主键。 */
    void setRelayTemplateId(int value) { m_relayTemplateId = value; }

    /** @brief 返回任务创建时保存的继电器型号名称快照。 */
    const QString &relayModel() const { return m_relayModel; }
    /** @brief 设置继电器型号名称快照。 @param value 型号名称。 */
    void setRelayModel(const QString &value) { m_relayModel = value; }

    /** @brief 返回关联的测试案例主键；-1表示尚未关联。 */
    int testCaseId() const { return m_testCaseId; }
    /** @brief 设置关联的测试案例主键。 @param value 案例主键。 */
    void setTestCaseId(int value) { m_testCaseId = value; }

    /** @brief 返回执行任务的操作员账号。 */
    const QString &operatorName() const { return m_operatorName; }
    /** @brief 设置执行任务的操作员账号。 @param value 操作员账号。 */
    void setOperatorName(const QString &value) { m_operatorName = value; }

    /** @brief 返回计划执行的循环次数。 */
    int cycleCount() const { return m_cycleCount; }
    /** @brief 设置计划执行的循环次数。 @param value 循环次数。 */
    void setCycleCount(int value) { m_cycleCount = value; }

    /** @brief 返回批次任务状态文本。 */
    const QString &status() const { return m_status; }
    /** @brief 设置批次任务状态文本。 @param value 规范化状态值。 */
    void setStatus(const QString &value) { m_status = value; }

    /** @brief 返回批次任务实际启动时间。 */
    const QDateTime &startTime() const { return m_startTime; }
    /** @brief 设置批次任务实际启动时间。 @param value 启动时间。 */
    void setStartTime(const QDateTime &value) { m_startTime = value; }

private:
    QString m_id;                         ///< calib_task UUID 主键。
    QString m_taskNo;                     ///< 面向用户显示的唯一任务编号。
    int m_relayTemplateId = -1;           ///< 继电器型号主键；-1 表示未关联。
    QString m_relayModel;                 ///< 型号名称快照。
    int m_testCaseId = -1;                ///< 测试案例主键；-1 表示未关联。
    QString m_operatorName;               ///< 执行任务的操作员账号。
    int m_cycleCount = 1;                 ///< 计划循环次数。
    QString m_status = QStringLiteral("PENDING"); ///< 批次任务状态。
    QDateTime m_startTime;                ///< 实际启动时间。
};

#endif // CALIBTASK_H
