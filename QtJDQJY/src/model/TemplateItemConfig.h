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

class TemplateItemConfig : public QObject
{
public:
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

    /** 测试位编号 0~8（冗余缓存，避免每次 JOIN）。 */
    int itemBit() const { return m_itemBit; }
    void setItemBit(int v) { m_itemBit = v; }

    /** 指标名称（冗余缓存，来自 TemplateItem）。 */
    QString itemName() const { return m_itemName; }
    void setItemName(const QString &v) { m_itemName = v; }

    /** 通道：'NC' / 'NO' / ''。 */
    QString channel() const { return m_channel; }
    void setChannel(const QString &v) { m_channel = v; }

    /** 计量单位（冗余缓存，来自 TemplateItem）。 */
    QString unit() const { return m_unit; }
    void setUnit(const QString &v) { m_unit = v; }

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

    bool enabled() const { return m_enabled; }
    void setEnabled(bool v) { m_enabled = v; }

    bool required() const { return m_required; }
    void setRequired(bool v) { m_required = v; }

private:
    int     m_linkId          = -1;
    int     m_relayTemplateId = -1;
    int     m_defId           = -1;
    int     m_itemBit         = 0;
    QString m_itemName;
    QString m_channel;
    QString m_unit;
    double  m_stdMin          = 0.0;
    double  m_stdMax          = 0.0;
    bool    m_hasMin          = false;
    bool    m_hasMax          = false;
    bool    m_enabled         = true;
    bool    m_required        = false;
};

#endif // TEMPLATEITEMCONFIG_H
