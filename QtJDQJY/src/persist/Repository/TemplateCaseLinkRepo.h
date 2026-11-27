/**
 * @file TemplateCaseLinkRepo.h
 * @brief 继电器型号、测试案例与指标选择关联数据访问对象。
 */
#ifndef TEMPLATECASELINKREPO_H
#define TEMPLATECASELINKREPO_H

#include "model/TemplateCaseMetricSelection.h"
#include <QList>
#include <QStringList>

/** @brief 专门访问 template_case_link 与 template_case_item_link。 */
class TemplateCaseLinkRepo final
{
public:
    /** @brief 查询型号已经关联的测试案例主键。 */
    static QList<int> findCaseIds(int templateId);
    /** @brief 查询当前关联指定案例的型号编码，供案例页只读展示。 */
    static QStringList findTemplateCodesForCase(int caseId);

    /** @brief 在一个事务内全量替换型号与测试案例的关联。 */
    static bool replaceCaseIds(int templateId, const QList<int> &caseIds,
        bool useOwnTransaction = true);

    /** @brief 查询型号在指定案例下选中的指标及触点通道。 */
    static QList<TemplateCaseMetricSelection> findMetricSelections(
        int templateId, int caseId);

    /** @brief 在一个事务内全量替换型号—案例的指标选择。 */
    static bool replaceMetricSelections(
        int templateId,
        int caseId,
        const QList<TemplateCaseMetricSelection> &selections,
        bool useOwnTransaction = true);
};

#endif // TEMPLATECASELINKREPO_H
