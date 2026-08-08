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
class TemplateItem;
class TemplateItemConfig;
class TestCase;

/**
 * @class TemplateService
 * @brief 型号库业务服务。
 *
 * 在 TemplateRepo 之上做一层薄封装：分页查询、指标配置中间表、
 * 关联案例管理，并在增删改成功后发射 templatesChanged 通知 UI 刷新。
 */
class TemplateService : public QObject
{
    Q_OBJECT
public:
    explicit TemplateService(QObject *parent = nullptr);

    // ===== 主表 CRUD（直接转发到 Repo，成功后发 templatesChanged） =====
    bool addTemplate(RelayTemplate *t);
    bool updateTemplate(RelayTemplate *t);
    bool deleteTemplate(int id);
    RelayTemplate *getTemplate(int id, QObject *parent = nullptr);

    // ===== 分页查询（keyword 匹配编码/名称；page 从 1 开始） =====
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

    // ===== 字典/候选数据（型号编辑对话框用，UI 不直接访问 Repo） =====
    /// 全部指标基础定义（template_item 字典表）
    QList<TemplateItem *> itemDefs(QObject *parent = nullptr);
    /// 全部测试案例（不分页，用于关联案例候选）
    QList<TestCase *> allTestCases(QObject *parent = nullptr);

signals:
    /// 型号被增删改后发出，供 UI 主动刷新
    void templatesChanged();
};

#endif // TEMPLATESERVICE_H
