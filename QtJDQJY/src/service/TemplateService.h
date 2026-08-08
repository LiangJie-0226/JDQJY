/**
 * @file TemplateService.h
 * @brief 型号库业务服务。
 *
 * Author : LiangJie
 * Created: 2026-04-29
 * Updated: 2026-05-07  接口改为 TemplateItemConfig（中间表配置模型）
 *
 * 在 TemplateRepo 之上做一层薄封装，便于将来增加缓存、校验、
 * 主从同步等横切关注点。
 */
#ifndef TEMPLATESERVICE_H
#define TEMPLATESERVICE_H

#include <QObject>
#include <QList>
#include <QString>
#include "model/TemplateCaseMetricSelection.h"

class RelayTemplate;
class TemplateItemConfig;

class TemplateService : public QObject
{
    Q_OBJECT
public:
    explicit TemplateService(QObject *parent = nullptr);

    // ===== 主表 CRUD（直接转发到 Repo）=====
    bool addTemplate(RelayTemplate *t);
    bool updateTemplate(RelayTemplate *t);
    bool deleteTemplate(int id);
    RelayTemplate *getTemplate(int id, QObject *parent = nullptr);

    // ===== 分页查询 =====
    QList<RelayTemplate *> page(const QString &keyword, int page, int pageSize, QObject *parent = nullptr);
    int totalCount(const QString &keyword);

    QList<RelayTemplate *> pageFiltered(const QString &keyword,
        const QString &voltageType, int contactGroups,
        int page, int pageSize, QObject *parent = nullptr);
    int totalCountFiltered(const QString &keyword, const QString &voltageType, int contactGroups);

    // ===== 指标配置中间表 =====
    /// 查询某型号的全部指标配置行（JOIN template_item 获取名称/单位，按 item_bit, channel 升序）
    QList<TemplateItemConfig *> templateItemConfigs(int templateId, QObject *parent = nullptr);

    /// 全量替换指标配置行（事务），成功后发出 templatesChanged
    bool saveTemplateItemConfigs(int templateId, const QList<TemplateItemConfig *> &items);

    // ===== 关联案例 =====
    QList<int> linkedCaseIds(int templateId);
    bool       saveLinkedCases(int templateId, const QList<int> &caseIds);
    QList<TemplateCaseMetricSelection> caseMetricSelections(int templateId, int caseId);
    bool saveCaseMetricSelections(
        int templateId, int caseId,
        const QList<TemplateCaseMetricSelection> &selections);

signals:
    /// 型号被增删改后发出，供 UI 主动刷新
    void templatesChanged();
};

#endif // TEMPLATESERVICE_H
