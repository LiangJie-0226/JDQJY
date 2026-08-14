/**
 * @file MeasureRecord.h
 * @brief 单个子任务、单轮次、单项指标的测量记录值对象。
 */
#ifndef MEASURERECORD_H
#define MEASURERECORD_H

#include "ModelEnums.h"

#include <QDateTime>
#include <QString>
#include <optional>

/**
 * @brief 与measure_record表对应的轻量值对象。
 *
 * 本类型不继承QObject，可安全地按值传递和批量保存。std::optional用于区分
 * “阈值为0”和“没有配置阈值”，valid用于区分有效零值与无效采样。
 */
class MeasureRecord
{
public:
    /** @brief 返回数据库自增主键；-1表示尚未持久化。 */
    qint64 id() const { return m_id; }
    /** @brief 设置数据库自增主键。 @param value 主键；未落库时使用-1。 */
    void setId(qint64 value) { m_id = value; }

    /** @brief 返回所属子任务UUID。 */
    const QString &subTaskId() const { return m_subTaskId; }
    /** @brief 设置所属子任务UUID。 @param value 已落库的sub_task主键。 */
    void setSubTaskId(const QString &value) { m_subTaskId = value; }

    /** @brief 返回型号指标关系主键；-1表示未关联。 */
    int templateLinkId() const { return m_templateLinkId; }
    /** @brief 设置型号指标关系主键。 @param value 关系主键；无关联时使用-1。 */
    void setTemplateLinkId(int value) { m_templateLinkId = value; }

    /** @brief 返回从1开始的测试轮次。 */
    int cycleNo() const { return m_cycleNo; }
    /** @brief 设置测试轮次。 @param value 从1开始的轮次序号。 */
    void setCycleNo(int value) { m_cycleNo = value; }

    /** @brief 返回协议与数据库共用的指标位编号0～11。 */
    int itemBit() const { return m_itemBit; }
    /** @brief 设置指标位编号。 @param value BACP指标位，范围0～11。 */
    void setItemBit(int value) { m_itemBit = value; }

    /** @brief 返回指标通道；普通指标为空，触点电阻为NC或NO。 */
    const QString &channel() const { return m_channel; }
    /** @brief 设置指标通道。 @param value NC、NO或空字符串。 */
    void setChannel(const QString &value) { m_channel = value; }

    /** @brief 返回指标名称快照。 */
    const QString &itemName() const { return m_itemName; }
    /** @brief 设置指标名称快照。 @param value 任务执行时使用的指标名称。 */
    void setItemName(const QString &value) { m_itemName = value; }

    /** @brief 返回计量单位快照。 */
    const QString &unit() const { return m_unit; }
    /** @brief 设置计量单位快照。 @param value V、mA、mΩ、ms等工程单位。 */
    void setUnit(const QString &value) { m_unit = value; }

    /** @brief 返回可选标准下限。 */
    const std::optional<double> &minimum() const { return m_minimum; }
    /** @brief 设置可选标准下限。 @param value 无值表示不判定下限。 */
    void setMinimum(const std::optional<double> &value) { m_minimum = value; }

    /** @brief 返回可选标准上限。 */
    const std::optional<double> &maximum() const { return m_maximum; }
    /** @brief 设置可选标准上限。 @param value 无值表示不判定上限。 */
    void setMaximum(const std::optional<double> &value) { m_maximum = value; }

    /** @brief 返回转换到unit所表示工程单位后的实测值。 */
    double value() const { return m_value; }
    /** @brief 设置工程单位实测值。 @param value 数值单位由unit字段定义。 */
    void setValue(double value) { m_value = value; }

    /** @brief 返回采样是否有效；无效时不得把value解释为有效零值。 */
    bool valid() const { return m_valid; }
    /** @brief 设置采样有效性。 @param value true表示value可用于计算和判定。 */
    void setValid(bool value) { m_valid = value; }

    /** @brief 返回判定结果枚举。 */
    TestOutcome outcome() const { return m_outcome; }
    /** @brief 设置单项判定结果。 @param value 待保存的规范判定枚举。 */
    void setOutcome(TestOutcome value) { m_outcome = value; }

    /** @brief 返回零基工位编号；-1表示未绑定。 */
    int slot() const { return m_slot; }
    /** @brief 设置零基工位编号。 @param value 0～7；未绑定时使用-1。 */
    void setSlot(int value) { m_slot = value; }

    /** @brief 返回MCU统一计时基准下的微秒时间戳。 */
    quint32 timestampUs() const { return m_timestampUs; }
    /** @brief 设置MCU微秒时间戳。 @param value 本轮统一时基下的时间戳。 */
    void setTimestampUs(quint32 value) { m_timestampUs = value; }

    /** @brief 返回MCU上报的采样或计算故障位图。 */
    quint32 faultFlags() const { return m_faultFlags; }
    /** @brief 设置MCU故障位图。 @param value BACP METRIC_RESULT故障位。 */
    void setFaultFlags(quint32 value) { m_faultFlags = value; }

    /** @brief 返回数据库记录创建时间。 */
    const QDateTime &createdAt() const { return m_createdAt; }
    /** @brief 设置数据库记录创建时间。 @param value 创建时间。 */
    void setCreatedAt(const QDateTime &value) { m_createdAt = value; }

private:
    qint64 m_id = -1;                         ///< measure_record自增主键。
    QString m_subTaskId;                      ///< 所属sub_task UUID。
    int m_templateLinkId = -1;                ///< template_item_link主键。
    int m_cycleNo = 1;                        ///< 从1开始的测试轮次。
    int m_itemBit = -1;                       ///< 指标位编号0～11。
    QString m_channel;                        ///< 指标通道NC、NO或空。
    QString m_itemName;                       ///< 指标名称快照。
    QString m_unit;                           ///< 计量单位快照。
    std::optional<double> m_minimum;           ///< 可选判定下限。
    std::optional<double> m_maximum;           ///< 可选判定上限。
    double m_value = 0.0;                     ///< 工程单位实测值。
    bool m_valid = false;                     ///< 是否具有有效测量值。
    TestOutcome m_outcome = TestOutcome::Pending; ///< 单项判定结果。
    int m_slot = -1;                          ///< 零基工位编号。
    quint32 m_timestampUs = 0U;               ///< MCU微秒时间戳。
    quint32 m_faultFlags = 0U;                ///< MCU采样、捕获或计算故障位图。
    QDateTime m_createdAt;                    ///< 数据库创建时间。
};

#endif // MEASURERECORD_H
