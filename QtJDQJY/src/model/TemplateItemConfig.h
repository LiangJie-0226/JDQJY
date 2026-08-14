/**
 * @file TemplateItemConfig.h
 * @brief 型号测试指标配置（template_item_link 中间表）业务模型。
 *
 * Author : LiangJie
 * Created: 2026-05-07
 *
 * 每个 RelayTemplate 通过若干 TemplateItemConfig 行关联到 TemplateItem 基础定义，
 * 并在此模型中维护型号特定的阈值（std_min/std_max）与启用/必测状态。
 *
 * 接触电阻（item_bit=5）按通道拆分为 NC / NO 两行，channel 字段取 "NC" / "NO"；
 * 其余指标 channel 为空字符串。
 */
#ifndef TEMPLATEITEMCONFIG_H
#define TEMPLATEITEMCONFIG_H

#include <QObject>
#include <QString>
#include "ModelEnums.h"

/**
 * @brief 型号测试指标配置模型（template_item_link 中间表）。
 *
 * 将 RelayTemplate 关联到 TemplateItem，并保存型号特定的
 * 阈值、启用与必测状态。
 */
class TemplateItemConfig : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY(TemplateItemConfig)
public:
    /** @brief 构造空指标配置对象。 */
    explicit TemplateItemConfig(QObject *parent = nullptr) : QObject(parent) {}

    // 中间表主键（link_id）
    int linkId() const { return m_linkId; }
    void setLinkId(int v) { m_linkId = v; }

    /** 关联的型号 ID（relay_template_id）。 */
    int relayTemplateId() const { return m_relayTemplateId; }
    void setRelayTemplateId(int v) { m_relayTemplateId = v; }

    /** 关联的指标定义 ID（template_item_id）。 */
    int defId() const { return m_defId; }
    void setDefId(int v) { m_defId = v; }

    /** 测试位编号 0~11（冗余缓存，避免每次 JOIN）。 */
    int itemBit() const { return m_itemBit; }
    void setItemBit(int v) { m_itemBit = v; }

    /** 指标名称（冗余缓存，来自 TemplateItem）。 */
    const QString &itemName() const { return m_itemName; }
    void setItemName(const QString &v) { m_itemName = v; }

    /** 通道：'NC' / 'NO' / ''。 */
    const QString &channel() const { return m_channel; }
    void setChannel(const QString &v) { m_channel = v; }
    ContactChannel contactChannel() const { return contactChannelFromText(m_channel); }
    void setContactChannel(ContactChannel v) { m_channel = contactChannelToText(v); }

    /** 计量单位（冗余缓存，来自 TemplateItem）。 */
    const QString &unit() const { return m_unit; }
    void setUnit(const QString &v) { m_unit = v; }

    /** @brief 返回指标字典中的描述/备注。 */
    const QString &description() const { return m_description; }
    /** @brief 设置指标字典中的描述/备注。 @param v template_item.description。 */
    void setDescription(const QString &v) { m_description = v; }

    /** 标准下限；hasMin()==false 表示无下限要求。 */
    double stdMin() const { return m_stdMin; }
    bool   hasMin() const { return m_hasMin; }
    void   setStdMin(double v) { m_stdMin = v; m_hasMin = true; }
    void   clearStdMin() { m_stdMin = 0.0; m_hasMin = false; }

    /** 标准上限；hasMax()==false 表示无上限要求。 */
    double stdMax() const { return m_stdMax; }
    bool   hasMax() const { return m_hasMax; }
    void   setStdMax(double v) { m_stdMax = v; m_hasMax = true; }
    void   clearStdMax() { m_stdMax = 0.0; m_hasMax = false; }

    /** @brief 该指标是否在此型号下启用。 */
    bool enabled() const { return m_enabled; }
    void setEnabled(bool v) { m_enabled = v; }

    /** @brief 该指标是否为必测项。 */
    bool required() const { return m_required; }
    void setRequired(bool v) { m_required = v; }

private:
    int     m_linkId          = -1;   ///< 中间表主键（link_id）
    int     m_relayTemplateId = -1;   ///< 关联型号 ID（relay_template_id）
    int     m_defId           = -1;   ///< 关联指标定义 ID（template_item_id）
    int     m_itemBit         = 0;    ///< 测试位编号（冗余缓存）
    QString m_itemName;               ///< 指标名称（冗余缓存）
    QString m_channel;                ///< 通道："NC" / "NO" / ""
    QString m_unit;                   ///< 计量单位（冗余缓存）
    QString m_description;            ///< 指标字典描述/备注（冗余缓存）
    double  m_stdMin          = 0.0;  ///< 型号特定标准下限
    double  m_stdMax          = 0.0;  ///< 型号特定标准上限
    bool    m_hasMin          = false; ///< 是否存在下限要求
    bool    m_hasMax          = false; ///< 是否存在上限要求
    bool    m_enabled         = true;  ///< 是否启用
    bool    m_required        = false; ///< 是否必测
};

#endif // TEMPLATEITEMCONFIG_H
