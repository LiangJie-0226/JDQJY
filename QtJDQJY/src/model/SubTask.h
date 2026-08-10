/**
 * @file SubTask.h
 * @brief SubTask 模型：批次中单只继电器的测试子任务（含槽位）。
 *
 * Author : LiangJie
 * Created: 2026-08-08
 */
#pragma once
#include <QObject>
#include <QString>
#include <QDateTime>

class SubTask : public QObject
{
    Q_OBJECT
public:
    explicit SubTask(QObject *parent = nullptr);
    ~SubTask() override = default;

    const QString &id() const { return m_id; }
    void setId(const QString &v) { m_id = v; }

    const QString &calibTaskId() const { return m_calibTaskId; }
    void setCalibTaskId(const QString &v) { m_calibTaskId = v; }

    int testCaseId() const { return m_testCaseId; }
    void setTestCaseId(int v) { m_testCaseId = v; }

    const QString &relaySn() const { return m_relaySn; }
    void setRelaySn(const QString &v) { m_relaySn = v; }

    /* 槽位（0基，对应板卡ID-1；-1=未绑定） */
    int slot() const { return m_slot; }
    void setSlot(int v)
    {
        if (m_slot == v) return;
        m_slot = v;
        emit slotChanged(m_slot);
    }

    int cycleCount() const { return m_cycleCount; }
    void setCycleCount(int v) { m_cycleCount = v; }

    int passCount() const { return m_passCount; }
    void setPassCount(int v) { m_passCount = v; }

    int failCount() const { return m_failCount; }
    void setFailCount(int v) { m_failCount = v; }

    const QString &result() const { return m_result; }
    void setResult(const QString &v)
    {
        if (m_result == v) return;
        m_result = v;
        emit resultChanged(m_result);
    }

    int failItems() const { return m_failItems; }
    void setFailItems(int v) { m_failItems = v; }

    const QDateTime &startedAt() const { return m_startedAt; }
    void setStartedAt(const QDateTime &v) { m_startedAt = v; }

    const QDateTime &finishedAt() const { return m_finishedAt; }
    void setFinishedAt(const QDateTime &v) { m_finishedAt = v; }

    const QDateTime &createdAt() const { return m_createdAt; }
    void setCreatedAt(const QDateTime &v) { m_createdAt = v; }

signals:
    /* 属性变更通知：槽位变化时触发，供 UI 绑定或路由刷新。 */
    void slotChanged(int slot);
    /* 属性变更通知：判定结果变化时触发，供 UI 同步状态。 */
    void resultChanged(const QString &result);

private:
    QString  m_id;
    QString  m_calibTaskId;
    int      m_testCaseId = -1;
    QString  m_relaySn;
    int      m_slot = -1;
    int      m_cycleCount = 0;
    int      m_passCount = 0;
    int      m_failCount = 0;
    QString  m_result = QStringLiteral("PENDING");
    int      m_failItems = 0;
    QDateTime m_startedAt;
    QDateTime m_finishedAt;
    QDateTime m_createdAt;
};
