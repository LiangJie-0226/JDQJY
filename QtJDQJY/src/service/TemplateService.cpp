/**
 * @file TemplateService.cpp
 * @brief TemplateService 实现：薄包装 TemplateRepo + 变更通知。
 *
 * Author : LiangJie
 * Created: 2026-04-29
 * Updated: 2026-05-07  改为 TemplateItemConfig 接口
 */
#include "TemplateService.h"
#include "persist/Repository/TemplateRepo.h"
#include "persist/Repository/TestCaseRepo.h"
#include "model/RelayTemplate.h"
#include "model/TemplateItemConfig.h"

TemplateService::TemplateService(QObject *parent)
    : QObject(parent) {}

bool TemplateService::addTemplate(RelayTemplate *t)
{
    bool ok = TemplateRepo::insert(t);
    if (ok) emit templatesChanged();
    return ok;
}

bool TemplateService::updateTemplate(RelayTemplate *t)
{
    bool ok = TemplateRepo::update(t);
    if (ok) emit templatesChanged();
    return ok;
}

bool TemplateService::deleteTemplate(int id)
{
    bool ok = TemplateRepo::remove(id);
    if (ok) emit templatesChanged();
    return ok;
}

RelayTemplate *TemplateService::getTemplate(int id, QObject *parent)
{
    return TemplateRepo::getById(id, parent);
}

QList<RelayTemplate *> TemplateService::page(const QString &keyword, int page, int pageSize, QObject *parent)
{
    if (page < 1) page = 1;
    int offset = (page - 1) * pageSize;
    return TemplateRepo::list(keyword, offset, pageSize, parent);
}

int TemplateService::totalCount(const QString &keyword)
{
    return TemplateRepo::count(keyword);
}

QList<RelayTemplate *> TemplateService::pageFiltered(
    const QString &keyword, const QString &voltageType, int contactGroups,
    int page, int pageSize, QObject *parent)
{
    if (page < 1) page = 1;
    int offset = (page - 1) * pageSize;
    return TemplateRepo::listFiltered(keyword, voltageType, contactGroups, offset, pageSize, parent);
}

int TemplateService::totalCountFiltered(
    const QString &keyword, const QString &voltageType, int contactGroups)
{
    return TemplateRepo::countFiltered(keyword, voltageType, contactGroups);
}

QList<TemplateItemConfig *> TemplateService::templateItemConfigs(int templateId, QObject *parent)
{
    return TemplateRepo::listItemConfigs(templateId, parent);
}

bool TemplateService::saveTemplateItemConfigs(int templateId, const QList<TemplateItemConfig *> &items)
{
    bool ok = TemplateRepo::replaceItemConfigs(templateId, items);
    if (ok) emit templatesChanged();
    return ok;
}

QList<int> TemplateService::linkedCaseIds(int templateId)
{
    return TemplateRepo::caseLinkIds(templateId);
}

bool TemplateService::saveLinkedCases(int templateId, const QList<int> &caseIds)
{
    bool ok = TemplateRepo::setCaseLinks(templateId, caseIds);
    if (ok) emit templatesChanged();
    return ok;
}

QList<TemplateCaseMetricSelection> TemplateService::caseMetricSelections(
    int templateId, int caseId)
{
    return TemplateRepo::caseMetricSelections(templateId, caseId);
}

bool TemplateService::saveCaseMetricSelections(
    int templateId, int caseId,
    const QList<TemplateCaseMetricSelection> &selections)
{
    const bool ok = TemplateRepo::replaceCaseMetricSelections(
        templateId, caseId, selections);
    if (ok) emit templatesChanged();
    return ok;
}

QList<TemplateItem *> TemplateService::itemDefs(QObject *parent)
{
    return TemplateRepo::listItemDefs(parent);
}

QList<TestCase *> TemplateService::allTestCases(QObject *parent)
{
    return TestCaseRepo::all(parent);
}
