/**
 * @file MeasureRecord.h
 * @brief MeasureRecord 模型：单只继电器某一轮次某一指标的实测值（含槽位）。
 *
 * Author : LiangJie
 * Created: 2026-08-08
 */
#pragma once
#include <QObject>
#include <QString>

class MeasureRecord : public QObject
{
    Q_OBJECT
public:
    explicit MeasureRecord(QObject *parent = nullptr);
    ~MeasureRecord() override = default;

    qint64 id() const { return m_id; }
    void setId(qint64 v) { m_id = v; }

    const QString &subTaskId() const { return m_subTaskId; }
    void setSubTaskId(const QString &v) { m_subTaskId = v; }

    int templateLinkId() const { return m_templateLinkId; }
    void setTemplateLinkId(int v) { m_templateLinkId = v; }

    int cycleNo() const { return m_cycleNo; }
    void setCycleNo(int v) { m_cycleNo = v; }

    const QString &itemName() const { return m_itemName; }
    void setItemName(const QString &v) { m_itemName = v; }

    const QString &unit() const { return m_unit; }
    void setUnit(const QString &v) { m_unit = v; }

    double stdMin() const { return m_stdMin; }
    void setStdMin(double v) { m_stdMin = v; }

    double stdMax() const { return m_stdMax; }
    void setStdMax(double v) { m_stdMax = v; }

    double value() const { return m_value; }
    void setValue(double v) { m_value = v; }

    const QString &result() const { return m_result; }
    void setResult(const QString &v)
    {
        if (m_result == v) return;
        m_result = v;
        emit resultChanged(m_result);
    }

    /* 槽位（0基，对应板卡ID-1；-1=未绑定） */
    int slot() const { return m_slot; }
    void setSlot(int v)
    {
        if (m_slot == v) return;
        m_slot = v;
        emit slotChanged(m_slot);
    }

signals:
    /* 属性变更通知：槽位变化时触发，供 UI 绑定或路由刷新。 */
    void slotChanged(int slot);
    /* 属性变更通知：判定结果变化时触发，供 UI 同步状态。 */
    void resultChanged(const QString &result);

private:
    qint64  m_id = -1;
    QString m_subTaskId;
    int     m_templateLinkId = -1;
    int     m_cycleNo = 1;
    QString m_itemName;
    QString m_unit;
    double  m_stdMin = 0.0;
    double  m_stdMax = 0.0;
    double  m_value = 0.0;
    QString m_result = QStringLiteral("PENDING");
    int     m_slot = -1;
};
