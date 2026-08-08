/**
 * @file TemplateCaseMetricSelection.h
 * @brief 继电器型号关联测试案例时选择的测试指标。
 */
#ifndef TEMPLATECASEMETRICSELECTION_H
#define TEMPLATECASEMETRICSELECTION_H

#include <QString>

/**
 * @brief 型号—案例关联中的单个指标通道。
 *
 * 指标名称来自template_item；阈值、启用和必测属性来自template_item_link。
 * XML不保存测试指标，任务启动时直接从三方关联表生成指标快照。
 */
struct TemplateCaseMetricSelection
{
    int itemBit = -1;   ///< 测试位编号（来自 template_item）
    QString name;       ///< 指标名称
    QString channel;    ///< 通道："NC" / "NO" / 空
};

#endif // TEMPLATECASEMETRICSELECTION_H
