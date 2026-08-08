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

class TemplateRepo
{
public:
    // ===== relay_template 主表 =====

    static bool insert(RelayTemplate *t);
    static bool update(RelayTemplate *t);
    static bool remove(int id);
    static RelayTemplate *getById(int id, QObject *parent = nullptr);
    static QList<RelayTemplate *> list(const QString &keyword, int offset, int limit, QObject *parent = nullptr);
    static QList<RelayTemplate *> listFiltered(const QString &keyword,
        const QString &voltageType, int contactGroups,
        int offset, int limit, QObject *parent = nullptr);
    static int count(const QString &keyword);
    static int countFiltered(const QString &keyword, const QString &voltageType, int contactGroups);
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

    static QList<int> caseLinkIds(int templateId);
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
