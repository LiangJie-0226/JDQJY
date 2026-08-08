/**
 * @file TemplateRepo.h
 * @brief relay_template / template_item / template_item_link / template_case_link 数据访问对象。
 *
 * Author : LiangJie
 * Created: 2026-04-26
 * Updated: 2026-05-07  template_item 改为基础定义表，新增 template_item_link 中间表
 *
 * 提供型号库 CRUD、分页/搜索、指标定义查询、型号指标配置读写、案例关联绑定。
 * 所有方法均为静态，直接调 Database 单例。返回的对象指针由调用方负责 delete。
 */
#ifndef TEMPLATEREPO_H
#define TEMPLATEREPO_H

#include <QList>
#include <QString>
#include "model/TemplateCaseMetricSelection.h"

class RelayTemplate;
class TemplateItem;
class TemplateItemConfig;
class QObject;

/**
 * @brief 型号库与指标配置数据访问对象。
 *
 * 覆盖 relay_template 主表 CRUD、template_item 字典查询、
 * template_item_link 指标配置读写、template_case_link 案例关联
 * 以及 template_case_item_link 型号—案例指标选择。所有方法均为静态。
 */
class TemplateRepo
{
public:
    // ===== relay_template 主表 =====

    /// 插入新型号，成功后回写自增 id 与创建/更新时间
    static bool insert(RelayTemplate *t);
    /// 全字段更新（id 必须有效），成功后回写 updated_at
    static bool update(RelayTemplate *t);
    /// 删除指定 id 的型号
    static bool remove(int id);
    /// 取单条型号并填充阈值计算属性；不存在返回 nullptr
    static RelayTemplate *getById(int id, QObject *parent = nullptr);
    /// 分页列表查询：keyword 同时匹配 code/model_name/manufacturer，按更新时间降序
    static QList<RelayTemplate *> list(const QString &keyword, int offset, int limit, QObject *parent = nullptr);
    /// 带过滤器的分页列表查询：voltageType 精确匹配，contactGroups<=0 表示不过滤
    static QList<RelayTemplate *> listFiltered(const QString &keyword,
        const QString &voltageType, int contactGroups,
        int offset, int limit, QObject *parent = nullptr);
    /// 与 list 同条件下的总记录数
    static int count(const QString &keyword);
    /// 与 listFiltered 同条件下的总记录数
    static int countFiltered(const QString &keyword, const QString &voltageType, int contactGroups);
    /// 全部型号（不分页，上限 1000 条，用于下拉框等）
    static QList<RelayTemplate *> all(QObject *parent = nullptr);

    /// 从 template_item_link 查询阈值数据并填充到 RelayTemplate 的计算属性
    static void hydrateThresholds(RelayTemplate *t);

    // ===== template_item 基础定义表 =====

    /// 取全部指标基础定义（字典表，全局 9 行）
    static QList<TemplateItem *> listItemDefs(QObject *parent = nullptr);

    // ===== template_item_link 中间表（型号指标配置） =====

    /// 取指定型号的全部指标配置行（JOIN template_item 获取名称/单位，按 item_bit, channel 升序）
    static QList<TemplateItemConfig *> listItemConfigs(int templateId, QObject *parent = nullptr);

    /// 全量替换：先删除该型号下所有配置行，再批量插入。事务执行。
    static bool replaceItemConfigs(int templateId, const QList<TemplateItemConfig *> &items);

    // ===== template_case_link 关联表 =====

    /// 查询型号已关联的案例 id 列表（按案例 id 升序）
    static QList<int> caseLinkIds(int templateId);
    /// 全量替换型号—案例关联：先删后插，事务执行
    static bool setCaseLinks(int templateId, const QList<int> &caseIds);

    // ===== template_case_item_link 型号—案例指标关联 =====

    /// 查询某型号在某案例下选择的指标通道。
    static QList<TemplateCaseMetricSelection> caseMetricSelections(
        int templateId, int caseId);

    /// 全量替换某型号—案例的指标选择。
    static bool replaceCaseMetricSelections(
        int templateId, int caseId,
        const QList<TemplateCaseMetricSelection> &selections);
};

#endif // TEMPLATEREPO_H
