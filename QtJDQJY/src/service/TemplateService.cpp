/**
 * @file TemplateService.cpp
 * @brief TemplateService 实现：薄包装 TemplateRepo + 变更通知。
 *
 * Author : LiangJie
 * Created: 2026-04-29
 * Updated: 2026-05-07  改为 TemplateItemConfig 接口
 */
#include "TemplateService.h"
#include "persist/Database.h"
#include "persist/TransactionGuard.h"
#include "persist/Repository/TemplateCaseLinkRepo.h"
#include "persist/Repository/TemplateMetricRepo.h"
#include "persist/Repository/TemplateRepo.h"
#include "persist/Repository/TestCaseRepo.h"
#include "model/RelayTemplate.h"
#include "model/TemplateItemConfig.h"

#include <QSqlQuery>

TemplateService::TemplateService(QObject *parent)
    : QObject(parent) {}

/**
 * @brief 新增继电器型号，成功后 emit templatesChanged()。
 * @param t RelayTemplate 对象指针。
 * @return 插入成功返回 true。
 */
bool TemplateService::addTemplate(RelayTemplate *t)
{
    bool ok = TemplateRepo::insert(t);
    if (ok) emit templatesChanged();
    return ok;
}

/**
 * @brief 更新已有型号，成功后 emit templatesChanged()。
 * @param t RelayTemplate 对象指针。
 * @return 更新成功返回 true。
 */
bool TemplateService::updateTemplate(RelayTemplate *t)
{
    bool ok = TemplateRepo::update(t);
    if (ok) emit templatesChanged();
    return ok;
}

bool TemplateService::saveConfiguration(RelayTemplate *model, bool creating,
    const QList<TemplateItemConfig *> &items,
    const QMap<int, QList<TemplateCaseMetricSelection>> &cases, QString *error)
{
    if (!model)
        return false;
    const int originalId = model->id();
    const auto fail = [&](const QString &message) {
        model->setId(originalId);
        if (error)
            *error = message;
        return false;
    };
    TransactionGuard transaction(Database::instance());
    if (!transaction)
        return fail(tr("无法开始保存型号配置。"));
    if (!(creating ? TemplateRepo::insert(model) : TemplateRepo::update(model)))
        return fail(tr("无法保存型号基本信息。"));
    const int id = model->id();
    if (!TemplateMetricRepo::replaceByTemplate(id, items, false))
        return fail(tr("无法保存测试项目。"));
    if (!TemplateCaseLinkRepo::replaceCaseIds(id, cases.keys(), false))
        return fail(tr("无法保存案例关联。"));
    for (auto it = cases.cbegin(); it != cases.cend(); ++it) {
        if (!TemplateCaseLinkRepo::replaceMetricSelections(id, it.key(), it.value(), false))
            return fail(tr("无法保存案例 %1 的测试指标。").arg(it.key()));
    }
    if (!transaction.commit())
        return fail(tr("无法提交型号配置。"));
    emit templatesChanged();
    return true;
}

/**
 * @brief 按主键删除型号，成功后 emit templatesChanged()。
 * @param id relay_template_id。
 * @return 删除成功返回 true。
 */
bool TemplateService::deleteTemplate(int id, QString *errorText)
{
    QSqlQuery query = Database::instance()->prepare(
        "SELECT COUNT(*) FROM calib_task WHERE relay_template_id=?");
    query.addBindValue(id);
    if (!query.exec() || !query.next()) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("删除前引用检查失败");
        return false;
    }
    if (query.value(0).toInt() > 0) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("该型号已被批次任务引用，禁止删除");
        return false;
    }
    bool ok = TemplateRepo::remove(id);
    if (ok) emit templatesChanged();
    return ok;
}

/**
 * @brief 按主键查询单条型号（含指标配置）。
 * @param id     relay_template_id。
 * @param parent QObject 父对象。
 * @return 查到时返回 RelayTemplate；未查到返回 nullptr。
 */
RelayTemplate *TemplateService::getTemplate(int id, QObject *parent)
{
    return TemplateRepo::findById(id, parent);
}

/**
 * @brief 多条件过滤 + 分页查询型号列表。
 * @param keyword       关键词模糊匹配。
 * @param voltageType   电压类型过滤。
 * @param contactGroups 触点组数过滤。
 * @param page          页码（1基）。
 * @param pageSize      每页记录数。
 * @param parent        QObject 父对象。
 * @return RelayTemplate 列表。
 */
QList<RelayTemplate *> TemplateService::pageFiltered(
    const QString &keyword, const QString &voltageType, int contactGroups,
    int page, int pageSize, QObject *parent)
{
    if (page < 1) page = 1;
    int offset = (page - 1) * pageSize;
    return TemplateRepo::findPageFiltered(
        keyword, voltageType, contactGroups, offset, pageSize, parent);
}

/**
 * @brief 统计多条件过滤下的型号总数。
 * @param keyword       关键词过滤。
 * @param voltageType   电压类型过滤。
 * @param contactGroups 触点组数过滤。
 * @return 匹配的记录总数。
 */
int TemplateService::totalCountFiltered(
    const QString &keyword, const QString &voltageType, int contactGroups)
{
    return TemplateRepo::countFiltered(keyword, voltageType, contactGroups);
}

/**
 * @brief 查询某个型号关联的全部指标配置。
 * @param templateId relay_template_id。
 * @param parent     QObject 父对象。
 * @return TemplateItemConfig 列表。
 */
QList<TemplateItemConfig *> TemplateService::templateItemConfigs(int templateId, QObject *parent)
{
    return TemplateMetricRepo::findByTemplate(templateId, parent);
}

/**
 * @brief 事务内保存型号指标配置（先删后插），成功后 emit templatesChanged()。
 * @param templateId relay_template_id。
 * @param items      配置列表。
 * @return 全部写入成功返回 true。
 */
bool TemplateService::saveTemplateItemConfigs(int templateId, const QList<TemplateItemConfig *> &items)
{
    bool ok = TemplateMetricRepo::replaceByTemplate(templateId, items);
    if (ok) emit templatesChanged();
    return ok;
}

/**
 * @brief 查询型号关联的测试案例 ID 列表。
 * @param templateId relay_template_id。
 * @return test_case_id 列表。
 */
QList<int> TemplateService::linkedCaseIds(int templateId)
{
    return TemplateCaseLinkRepo::findCaseIds(templateId);
}

/**
 * @brief 事务内替换型号与案例的关联关系，成功后 emit templatesChanged()。
 * @param templateId relay_template_id。
 * @param caseIds    案例 ID 列表。
 * @return 全部写入成功返回 true。
 */
bool TemplateService::saveLinkedCases(int templateId, const QList<int> &caseIds)
{
    bool ok = TemplateCaseLinkRepo::replaceCaseIds(templateId, caseIds);
    if (ok) emit templatesChanged();
    return ok;
}

/**
 * @brief 查询指定型号-案例组合下已选的指标项。
 * @param templateId relay_template_id。
 * @param caseId     test_case_id。
 * @return TemplateCaseMetricSelection 列表。
 */
QList<TemplateCaseMetricSelection> TemplateService::caseMetricSelections(
    int templateId, int caseId)
{
    return TemplateCaseLinkRepo::findMetricSelections(templateId, caseId);
}

/**
 * @brief 事务内替换指定型号-案例的指标选择，成功后 emit templatesChanged()。
 * @param templateId relay_template_id。
 * @param caseId     test_case_id。
 * @param selections 指标选择列表。
 * @return 全部写入成功返回 true。
 */
bool TemplateService::saveCaseMetricSelections(
    int templateId, int caseId,
    const QList<TemplateCaseMetricSelection> &selections)
{
    const bool ok = TemplateCaseLinkRepo::replaceMetricSelections(
        templateId, caseId, selections);
    if (ok) emit templatesChanged();
    return ok;
}

/**
 * @brief 列出所有测试指标定义（按 item_bit 排序）。
 * @param parent QObject 父对象。
 * @return TemplateItem 列表。
 */
QList<TemplateItem *> TemplateService::itemDefs(QObject *parent)
{
    return TemplateMetricRepo::findAllDefinitions(parent);
}

/**
 * @brief 取全部活跃测试案例（limit=1000）。
 * @param parent QObject 父对象。
 * @return TestCase 列表。
 */
QList<TestCase *> TemplateService::allTestCases(QObject *parent)
{
    return TestCaseRepo::findAllEnabled(parent);
}
