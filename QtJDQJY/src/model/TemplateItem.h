/**
 * @file TemplateItem.h
 * @brief 测试指标基础定义表（template_item）业务模型。
 *
 * Author : LiangJie
 * Created: 2026-05-06
 * Updated: 2026-05-07  改为纯基础定义模型（字典表），移除型号相关字段
 *
 * template_item 为全局唯一的指标定义表，每行对应一个测试位（item_bit 0~11）。
 * 型号具体的阈值配置由 template_item_link 中间表维护。
 */
#ifndef TEMPLATEITEM_H
#define TEMPLATEITEM_H

#include <QObject>
#include <QString>
#include "ModelEnums.h"

/**
 * @brief 测试指标基础定义模型（字典表）。
 *
 * 对应 template_item 表，每行对应一个测试位；
 * 型号具体阈值由 TemplateItemConfig 维护。
 */
class TemplateItem : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY(TemplateItem)
public:
    /** @brief 构造空指标定义对象。 */
    explicit TemplateItem(QObject *parent = nullptr) : QObject(parent) {}

    // 主键（template_item_id）
    int id() const { return m_id; }
    void setId(int v) { m_id = v; }

    /** 测试位编号 0~11。 */
    int itemBit() const { return m_itemBit; }
    void setItemBit(int v) { m_itemBit = v; }

    /** 指标名称（如"吸合电压"）。 */
    const QString &itemName() const { return m_itemName; }
    void setItemName(const QString &v) { m_itemName = v; }

    /** 计量单位（V/mΩ/ms/W/Ω）。 */
    const QString &unit() const { return m_unit; }
    void setUnit(const QString &v) { m_unit = v; }

    /** 默认标准下限；hasMin()==false 表示无下限要求。 */
    double stdMin() const { return m_stdMin; }
    bool   hasMin() const { return m_hasMin; }
    void   setStdMin(double v) { m_stdMin = v; m_hasMin = true; }
    void   clearStdMin() { m_stdMin = 0.0; m_hasMin = false; }

    /** 默认标准上限；hasMax()==false 表示无上限要求。 */
    double stdMax() const { return m_stdMax; }
    bool   hasMax() const { return m_hasMax; }
    void   setStdMax(double v) { m_stdMax = v; m_hasMax = true; }
    void   clearStdMax() { m_stdMax = 0.0; m_hasMax = false; }

    /** 描述/备注。 */
    const QString &description() const { return m_description; }
    void setDescription(const QString &v) { m_description = v; }

    /** 启用状态：1=启用，0=禁用。 */
    bool status() const { return m_status == RecordStatus::Active; }
    RecordStatus recordStatus() const { return m_status; }
    void setStatus(bool v) { m_status = v ? RecordStatus::Active : RecordStatus::Inactive; }
    void setRecordStatus(RecordStatus v) { m_status = v; }

private:
    int     m_id          = -1;     ///< 主键（template_item_id），-1 表示未持久化
    int     m_itemBit     = 0;      ///< 测试位编号 0~11
    QString m_itemName;             ///< 指标名称
    QString m_unit;                 ///< 计量单位
    double  m_stdMin      = 0.0;    ///< 默认标准下限
    double  m_stdMax      = 0.0;    ///< 默认标准上限
    bool    m_hasMin      = false;  ///< 是否存在下限要求
    bool    m_hasMax      = false;  ///< 是否存在上限要求
    QString m_description;          ///< 描述/备注
    RecordStatus m_status = RecordStatus::Active; ///< 启用状态。
};

#endif // TEMPLATEITEM_H
