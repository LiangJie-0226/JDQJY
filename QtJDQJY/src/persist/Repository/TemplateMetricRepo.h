/**
 * @file TemplateMetricRepo.h
 * @brief 测试指标字典及型号指标配置数据访问对象。
 */
#ifndef TEMPLATEMETRICREPO_H
#define TEMPLATEMETRICREPO_H

#include <QList>

class QObject;
class Database;
class TemplateItem;
class TemplateItemConfig;

/** @brief 专门访问 template_item 与 template_item_link。 */
class TemplateMetricRepo final
{
public:
    /** @brief 查询全部指标字典定义。 */
    static QList<TemplateItem *> findAllDefinitions(QObject *parent = nullptr, Database *source = nullptr);

    /** @brief 查询指定继电器型号的指标阈值及启用配置。 */
    static QList<TemplateItemConfig *> findByTemplate(
        int templateId, QObject *parent = nullptr, Database *source = nullptr);

    /** @brief 在一个事务内全量替换指定型号的指标配置。 */
    static bool replaceByTemplate(
        int templateId, const QList<TemplateItemConfig *> &configs,
        bool useOwnTransaction = true);
};

#endif // TEMPLATEMETRICREPO_H
