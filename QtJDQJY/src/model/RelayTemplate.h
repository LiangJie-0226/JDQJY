/**
 * @file RelayTemplate.h
 * @brief 继电器型号库模板（POD 业务模型）。
 *
 * 一个 RelayTemplate 描述某型号继电器的标称/极限参数集合，
 * 是测试任务判定 PASS/FAIL 的标准依据，也是型号库 CRUD 的载体。
 *
 * v3 新增字段：code（型号编码）、voltageType（结构化电压类型）、
 * ratedVoltage/ratedCurrent/powerMax、manufacturer、
 * enabledItems/requiredItems（测试项目位掩码）、status（启用状态）。
 *
 * 测试项目位定义（enabledItems / requiredItems 共用，12 bit）：
 *   bit0 COIL_POWER      线圈功率
 *   bit1 COIL_IMPEDANCE  线圈阻抗
 *   bit2 PICKUP_VOLTAGE  吸合电压
 *   bit3 HOLD_VOLTAGE    保持电压
 *   bit4 RELEASE_VOLTAGE 释放电压
 *   bit5 CONTACT_RESIST  接触电阻
 *   bit6 PICKUP_TIME     吸合时间
 *   bit7 RELEASE_TIME    释放时间
 *   bit8 PICKUP_BOUNCE_TIME  吸合回跳时间
 *   bit9 PICKUP_BREAK_TIME   吸合断开时间
 *   bit10 RELEASE_BREAK_TIME 释放断开时间
 *   bit11 RELEASE_BOUNCE_TIME 释放回跳时间
 */
#ifndef RELAYTEMPLATE_H
#define RELAYTEMPLATE_H

#include <QObject>
#include <QDateTime>

/**
 * @brief 继电器型号库模板模型。
 *
 * 对应 relay_template 表，全部为内联 setter/getter；
 * 各字段含义见成员变量行尾注释。
 */
class RelayTemplate : public QObject
{
    Q_OBJECT
public:
    /// 构造空模板对象。
    explicit RelayTemplate(QObject *parent = nullptr) : QObject(parent) {}

    // ===== 主键与时间戳 =====
    int id() const { return m_id; }
    void setId(int v) { m_id = v; }

    QDateTime createdAt() const { return m_createdAt; }
    void setCreatedAt(const QDateTime &v) { m_createdAt = v; }

    QDateTime updatedAt() const { return m_updatedAt; }
    void setUpdatedAt(const QDateTime &v) { m_updatedAt = v; }

    // ===== 标识与分类 =====
    /** 短型号编码，唯一业务键，如 "JZC32F-24DC" */
    QString code() const { return m_code; }
    void setCode(const QString &v) { m_code = v; }

    /** 型号全称，如 "JZC-32F DC24V 中间继电器" */
    QString modelName() const { return m_modelName; }
    void setModelName(const QString &v) { m_modelName = v; }

    /** 结构化电压类型，如 "DC24V"、"AC220V" */
    QString voltageType() const { return m_voltageType; }
    void setVoltageType(const QString &v) { m_voltageType = v; }

    /** 兼容旧字段的自由文本电压描述，如 "DC 5V" */
    QString coilVoltage() const { return m_coilVoltage; }
    void setCoilVoltage(const QString &v) { m_coilVoltage = v; }

    int contactGroups() const { return m_contactGroups; }   ///< 触点组数 (1/2/4)
    void setContactGroups(int v) { m_contactGroups = v; }

    /// 生产厂商。
    QString manufacturer() const { return m_manufacturer; }
    void setManufacturer(const QString &v) { m_manufacturer = v; }

    // ===== 电气参数 =====
    double ratedVoltage() const { return m_ratedVoltage; }  ///< 额定电压（V）
    void setRatedVoltage(double v) { m_ratedVoltage = v; }

    double ratedCurrent() const { return m_ratedCurrent; }  ///< 额定电流（A）
    void setRatedCurrent(double v) { m_ratedCurrent = v; }

    double holdVoltage() const { return m_holdVoltage; }    ///< 保持电压（V）
    void setHoldVoltage(double v) { m_holdVoltage = v; }

    double powerMax() const { return m_powerMax; }          ///< 功率上限（W）
    void setPowerMax(double v) { m_powerMax = v; }

    // ===== 线圈电阻范围（Ω）=====
    double coilRMin() const { return m_coilRMin; }
    void setCoilRMin(double v) { m_coilRMin = v; }

    double coilRMax() const { return m_coilRMax; }
    void setCoilRMax(double v) { m_coilRMax = v; }

    // ===== 接触电阻上限（mΩ）=====
    double contactRMaxNc() const { return m_contactRMaxNc; }
    void setContactRMaxNc(double v) { m_contactRMaxNc = v; }

    double contactRMaxNo() const { return m_contactRMaxNo; }
    void setContactRMaxNo(double v) { m_contactRMaxNo = v; }

    // ===== 电压阈值（V）=====
    double pickupVMax() const { return m_pickupVMax; }      ///< 吸合电压上限
    void setPickupVMax(double v) { m_pickupVMax = v; }

    double returnVMin() const { return m_returnVMin; }      ///< 释放电压下限
    void setReturnVMin(double v) { m_returnVMin = v; }

    // ===== 时间阈值（ms）=====
    double pickupTimeMaxMs() const { return m_pickupTimeMaxMs; }
    void setPickupTimeMaxMs(double v) { m_pickupTimeMaxMs = v; }

    double returnTimeMaxMs() const { return m_returnTimeMaxMs; }
    void setReturnTimeMaxMs(double v) { m_returnTimeMaxMs = v; }

    // ===== 测试项目位掩码（9 bit）=====
    /** 启用的测试项目位掩码（默认 0x1FF = 全部 9 项启用）*/
    int enabledItems() const { return m_enabledItems; }
    void setEnabledItems(int v) { m_enabledItems = v; }

    /** 必测项目位掩码（bit0,2,4,5 = 线圈功率/吸合/释放/接触电阻）*/
    int requiredItems() const { return m_requiredItems; }
    void setRequiredItems(int v) { m_requiredItems = v; }

    // ===== 状态与备注 =====
    /** "ACTIVE" 或 "INACTIVE" */
    QString status() const { return m_status; }
    void setStatus(const QString &v) { m_status = v; }

    /// 备注信息。
    QString notes() const { return m_notes; }
    void setNotes(const QString &v) { m_notes = v; }

private:
    int m_id = -1;                    ///< 主键 ID，-1 表示未持久化
    QDateTime m_createdAt;            ///< 创建时间
    QDateTime m_updatedAt;            ///< 最后更新时间
    QString m_code;                   ///< 型号编码（唯一业务键）
    QString m_modelName;              ///< 型号全称
    QString m_voltageType = "DC24V";  ///< 结构化电压类型
    QString m_coilVoltage = "DC 24V"; ///< 兼容旧字段的自由文本电压描述
    int m_contactGroups = 4;          ///< 触点组数（1/2/4）
    QString m_manufacturer;           ///< 生产厂商
    double m_ratedVoltage = 24.0;     ///< 额定电压（V）
    double m_ratedCurrent = 0.0;      ///< 额定电流（A）
    double m_holdVoltage = 0.0;       ///< 保持电压（V）
    double m_powerMax = 6.0;          ///< 功率上限（W）
    double m_coilRMin = 70.0;         ///< 线圈电阻下限（Ω）
    double m_coilRMax = 100.0;        ///< 线圈电阻上限（Ω）
    double m_contactRMaxNc = 100.0;   ///< NC 触点接触电阻上限（mΩ）
    double m_contactRMaxNo = 100.0;   ///< NO 触点接触电阻上限（mΩ）
    double m_pickupVMax = 3.75;       ///< 吸合电压上限（V）
    double m_returnVMin = 0.50;       ///< 释放电压下限（V）
    double m_pickupTimeMaxMs = 10.0;  ///< 吸合时间上限（ms）
    double m_returnTimeMaxMs = 5.0;   ///< 释放时间上限（ms）
    int m_enabledItems = 0x1FF;       ///< 启用测试项目位掩码（默认 9 bit 全置位）
    int m_requiredItems = 0x35;       ///< 必测项目位掩码（默认 bit0,2,4,5）
    QString m_status = "ACTIVE";      ///< 启用状态："ACTIVE" / "INACTIVE"
    QString m_notes;                  ///< 备注
};

#endif // RELAYTEMPLATE_H
