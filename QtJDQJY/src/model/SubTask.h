/**
 * @file SubTask.h
 * @brief SubTask 模型：批次中单只继电器的测试子任务（含槽位）。
 *
 * Author : LiangJie
 * Created: 2026-08-08
 */
#ifndef SUBTASK_H
#define SUBTASK_H
#include <QString>
#include <QDateTime>
#include "ModelEnums.h"

/**
 * @brief 批次中单只继电器的测试子任务模型。
 *
 * 每条 SubTask 对应一个批次中的一台被测继电器，绑定到 0 基槽位。
 * 承载该继电器的测试案例引用、结果判定、通过/失败计数与时间戳。
 * 该类型只保存数据，不继承 QObject，也不发射 UI 信号，可安全按值传递。
 */
class SubTask
{
public:
    /** @brief 构造空的可复制子任务数据对象。 */
    SubTask() = default;

    /** @brief 子任务 UUID。 */
    const QString &id() const { return m_id; }
    /** @brief 设置子任务UUID。 @param v UUID字符串。 */
    void setId(const QString &v) { m_id = v; }

    /** @brief 所属批次 ID。 */
    const QString &calibTaskId() const { return m_calibTaskId; }
    /** @brief 设置所属批次ID。 @param v 已落库的calib_task主键。 */
    void setCalibTaskId(const QString &v) { m_calibTaskId = v; }

    /** @brief 固定报告编号。 */
    const QString &reportNo() const { return m_reportNo; }
    /** @brief 设置固定报告编号。 */
    void setReportNo(const QString &v) { m_reportNo = v; }

    /** @brief 本子任务实际使用的型号主键。 */
    int relayTemplateId() const { return m_relayTemplateId; }
    /** @brief 设置型号主键。 */
    void setRelayTemplateId(int v) { m_relayTemplateId = v; }

    /** @brief 关联的测试案例主键。 */
    int testCaseId() const { return m_testCaseId; }
    /** @brief 设置关联测试案例主键。 @param v 案例主键。 */
    void setTestCaseId(int v) { m_testCaseId = v; }

    const QString &modelCodeSnapshot() const { return m_modelCodeSnapshot; }
    void setModelCodeSnapshot(const QString &v) { m_modelCodeSnapshot = v; }
    const QString &modelNameSnapshot() const { return m_modelNameSnapshot; }
    void setModelNameSnapshot(const QString &v) { m_modelNameSnapshot = v; }
    const QString &testCaseNameSnapshot() const { return m_testCaseNameSnapshot; }
    void setTestCaseNameSnapshot(const QString &v) { m_testCaseNameSnapshot = v; }
    const QString &testCaseVersionSnapshot() const { return m_testCaseVersionSnapshot; }
    void setTestCaseVersionSnapshot(const QString &v) { m_testCaseVersionSnapshot = v; }
    int plannedCycleCount() const { return m_plannedCycleCount; }
    void setPlannedCycleCount(int v) { m_plannedCycleCount = v; }

    /** @brief 当前任务使用的BACP 32位任务流水号。 */
    quint32 protocolTaskId() const { return m_protocolTaskId; }
    /** @brief 设置BACP任务流水号。 @param value MCU接受的32位任务ID。 */
    void setProtocolTaskId(quint32 value) { m_protocolTaskId = value; }

    /** @brief 被测继电器 SN（序列号）。 */
    const QString &relaySn() const { return m_relaySn; }
    /** @brief 设置被测继电器序列号。 @param v 扫码或人工录入的SN。 */
    void setRelaySn(const QString &v) { m_relaySn = v; }

    /** @brief 槽位（0 基，对应板卡 ID-1；-1 表示未绑定）。 */
    int slot() const { return m_slot; }
    /** @brief 设置零基槽位。 @param v 0～7；未绑定时使用-1。 */
    void setSlot(int v)
    {
        m_slot = v;
    }

    /** @brief 总测试循环次数。 */
    int cycleCount() const { return m_cycleCount; }
    /** @brief 设置实际完成循环次数。 @param v 非负轮次。 */
    void setCycleCount(int v) { m_cycleCount = v; }

    /** @brief 通过次数。 */
    int passCount() const { return m_passCount; }
    /** @brief 设置通过轮次数。 @param v 非负轮次。 */
    void setPassCount(int v) { m_passCount = v; }

    /** @brief 失败次数。 */
    int failCount() const { return m_failCount; }
    /** @brief 设置失败轮次数。 @param v 非负轮次。 */
    void setFailCount(int v) { m_failCount = v; }

    /** @brief 子任务判定结果（PENDING / PASS / FAIL）。 */
    const QString &result() const { return m_result; }
    /** @brief 返回字符串结果对应的类型安全枚举。 */
    TestOutcome outcome() const { return testOutcomeFromText(m_result); }
    /** @brief 设置规范化结果文本。 @param v PENDING、PASS、FAIL或ABORTED。 */
    void setResult(const QString &v)
    {
        m_result = v;
    }
    /** @brief 通过类型安全枚举设置结果。 @param value 判定结果枚举。 */
    void setOutcome(TestOutcome value) { setResult(testOutcomeToText(value)); }

    /** @brief 返回不合格指标位掩码；每一位与指标item_bit对应。 */
    int failItems() const { return m_failItems; }
    /** @brief 设置不合格指标位掩码。 @param v 指标位掩码。 */
    void setFailItems(int v) { m_failItems = v; }

    /** @brief 测试开始时间。 */
    const QDateTime &startedAt() const { return m_startedAt; }
    /** @brief 设置测试开始时间。 @param v MCU接受开始任务时的本机时间。 */
    void setStartedAt(const QDateTime &v) { m_startedAt = v; }

    /** @brief 测试结束时间。 */
    const QDateTime &finishedAt() const { return m_finishedAt; }
    /** @brief 设置测试结束时间。 @param v 收到完成或中止事件时的本机时间。 */
    void setFinishedAt(const QDateTime &v) { m_finishedAt = v; }

    /** @brief 数据库记录创建时间。 */
    const QDateTime &createdAt() const { return m_createdAt; }
    /** @brief 设置数据库记录创建时间。 @param v 创建时间。 */
    void setCreatedAt(const QDateTime &v) { m_createdAt = v; }

private:
    QString  m_id;                  ///< 子任务 UUID（主键）。
    QString  m_calibTaskId;         ///< 关联的校准/批次任务 ID。
    QString  m_reportNo;            ///< 创建后固定不变的报告编号。
    int      m_relayTemplateId = -1;///< 本子任务实际型号主键。
    int      m_testCaseId = -1;     ///< 关联测试案例主键；-1 表示未关联。
    QString  m_modelCodeSnapshot;    ///< 执行时型号编码。
    QString  m_modelNameSnapshot;    ///< 执行时型号名称。
    QString  m_testCaseNameSnapshot; ///< 执行时案例名称。
    QString  m_testCaseVersionSnapshot; ///< 执行时案例版本。
    int      m_plannedCycleCount = 1;///< 计划轮次数。
    quint32  m_protocolTaskId = 0U; ///< BACP任务流水号；0表示尚未下发。
    QString  m_relaySn;             ///< 被测继电器出厂序列号。
    int      m_slot = -1;           ///< 0 基槽位（对应板卡 ID-1）；-1 表示未分配。
    int      m_cycleCount = 0;      ///< 已执行的总循环次数。
    int      m_passCount = 0;       ///< 判定为合格的循环次数。
    int      m_failCount = 0;       ///< 判定为不合格的循环次数。
    QString  m_result = QStringLiteral("PENDING");  ///< 当前判定结果：PENDING/PASS/FAIL。
    int      m_failItems = 0;       ///< 不合格指标位掩码；0表示没有失败指标。
    QDateTime m_startedAt;          ///< 测试开始时间戳。
    QDateTime m_finishedAt;         ///< 测试结束时间戳。
    QDateTime m_createdAt;          ///< 数据库行创建时间戳。
};

#endif // SUBTASK_H
