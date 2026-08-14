/**
 * @file TemplateRepo.h
 * @brief 继电器型号主表 relay_template 数据访问对象。
 *
 * 本类只负责型号主记录；指标配置由 TemplateMetricRepo 负责，型号与案例
 * 关联由 TemplateCaseLinkRepo 负责，避免一个 Repository 同时维护多组关系表。
 */
#ifndef TEMPLATEREPO_H
#define TEMPLATEREPO_H

#include <QList>
#include <QString>

class QObject;
class RelayTemplate;

/** @brief relay_template 主表 CRUD、过滤和分页查询。 */
class TemplateRepo final
{
public:
    /** @brief 插入型号并回写主键和时间戳。 */
    static bool insert(RelayTemplate *relayTemplate);

    /** @brief 更新一条已经持久化的型号记录。 */
    static bool update(RelayTemplate *relayTemplate);

    /** @brief 删除指定主键的型号记录。 */
    static bool remove(int templateId);

    /** @brief 按主键查询型号，并填充由指标关系表派生的阈值缓存。 */
    static RelayTemplate *findById(int templateId, QObject *parent = nullptr);

    /** @brief 按关键词分页查询型号。 */
    static QList<RelayTemplate *> findPage(
        const QString &keyword,
        int offset,
        int limit,
        QObject *parent = nullptr);

    /** @brief 按关键词、电压类型和触点组数分页查询型号。 */
    static QList<RelayTemplate *> findPageFiltered(
        const QString &keyword,
        const QString &voltageType,
        int contactGroups,
        int offset,
        int limit,
        QObject *parent = nullptr);

    /** @brief 统计关键词匹配的型号数量。 */
    static int count(const QString &keyword);

    /** @brief 统计全部过滤条件匹配的型号数量。 */
    static int countFiltered(
        const QString &keyword,
        const QString &voltageType,
        int contactGroups);

    /** @brief 查询最多 1000 条启用型号，用于工作台选择器。 */
    static QList<RelayTemplate *> findAllEnabled(QObject *parent = nullptr);

    /** @brief 从型号指标关系表填充显示所需的派生阈值与指标位图。 */
    static void hydrateThresholds(RelayTemplate *relayTemplate);
};

#endif // TEMPLATEREPO_H
