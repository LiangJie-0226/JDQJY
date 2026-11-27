/**
 * @file TaskMetricService.cpp
 * @brief TaskMetricService实现。
 */
#include "TaskMetricService.h"

#include "persist/Repository/MeasureRecordRepo.h"
#include "persist/Repository/SubTaskMetricRuleRepo.h"
#include "persist/Repository/SubTaskRepo.h"
#include "persist/Repository/TemplateMetricRepo.h"
#include "model/TemplateItem.h"
#include "model/TemplateItemConfig.h"

#include <algorithm>
#include <utility>

TaskMetricService::TaskMetricService(QObject *parent)
    : QObject(parent)
{
}

bool TaskMetricService::load(const QString &subTaskId,
                             TaskMetricSnapshot *snapshot,
                             QString *error) const
{
    if (snapshot == nullptr || subTaskId.trimmed().isEmpty()) {
        if (error) *error = QStringLiteral("子任务编号为空");
        return false;
    }

    SubTaskHistoryRow row;
    if (!SubTaskRepo::findHistoryById(subTaskId, &row)) {
        if (error) *error = QStringLiteral("未找到子任务");
        return false;
    }

    TaskMetricSnapshot result;
    result.subTaskId = row.subTaskId;
    result.reportNo = row.reportNo;
    result.modelCode = row.modelCodeSnapshot.isEmpty()
        ? (row.modelCode.isEmpty() ? row.relayModel : row.modelCode)
        : row.modelCodeSnapshot;
    result.modelName = row.modelNameSnapshot.isEmpty()
        ? row.modelName : row.modelNameSnapshot;
    result.testCaseName = row.testCaseNameSnapshot.isEmpty()
        ? row.testCaseName : row.testCaseNameSnapshot;
    result.testCaseVersion = row.testCaseVersionSnapshot.isEmpty()
        ? row.testCaseVersion : row.testCaseVersionSnapshot;
    result.result = row.result;
    result.slot = row.slot;
    result.plannedCycleCount = qMax(1, row.plannedCycleCount);
    result.completedCycleCount = qMax(0, row.completedCycleCount);
    result.records = MeasureRecordRepo::findBySubTask(subTaskId);

    RelayTestProfile &profile = result.profile;
    profile.templateId = row.relayTemplateId;
    profile.templateCode = result.modelCode;
    profile.templateName = result.modelName;
    profile.testCaseId = row.testCaseId;
    profile.testCaseName = result.testCaseName;
    profile.testCaseVersion = result.testCaseVersion;
    profile.dutSerial = row.relaySn;
    profile.caseRule.cycleCount = quint16(qBound(1, result.plannedCycleCount, 65535));

    int maximumGroup = 0;
    const QList<SubTaskMetricRuleRow> rows =
        SubTaskMetricRuleRepo::findBySubTask(subTaskId);
    for (const SubTaskMetricRuleRow &rowRule : rows) {
        RelayMetricRule rule;
        rule.linkId = rowRule.templateLinkId;
        rule.itemBit = rowRule.itemBit;
        rule.name = rowRule.itemName;
        rule.channel = rowRule.channel;
        rule.unit = rowRule.unit;
        rule.required = rowRule.required;
        rule.hasMin = rowRule.minimum.has_value();
        rule.hasMax = rowRule.maximum.has_value();
        if (rule.hasMin) rule.minValue = rowRule.minimum.value();
        if (rule.hasMax) rule.maxValue = rowRule.maximum.value();
        profile.metrics.append(rule);
        if (rule.itemBit >= 0 && rule.itemBit < 16) {
            profile.enabledMetricMask |= quint16(1U << rule.itemBit);
            if (rule.required)
                profile.requiredMetricMask |= quint16(1U << rule.itemBit);
        }
    }
    profile.caseRule.metricMask = profile.enabledMetricMask;

    for (const MeasureRecord &record : std::as_const(result.records)) {
        const QString channel = record.channel().trimmed().toUpper();
        if ((channel.startsWith(QStringLiteral("NC"))
             || channel.startsWith(QStringLiteral("NO"))) && channel.size() > 2) {
            maximumGroup = qMax(maximumGroup, channel.mid(2).toInt());
        } else if (channel.startsWith(QLatin1Char('G'))) {
            maximumGroup = qMax(maximumGroup, channel.mid(1).toInt());
        }
    }
    profile.contactGroups = maximumGroup > 0 ? maximumGroup : 4;

    const auto modelStandards = TemplateMetricRepo::findByTemplate(row.relayTemplateId);
    for (const auto *item : modelStandards) {
        if (!item->hasMin() && !item->hasMax())
            continue;
        RelayMetricRule rule;
        rule.itemBit = item->itemBit();
        rule.channel = item->channel();
        rule.unit = item->unit();
        rule.hasMin = item->hasMin();
        rule.hasMax = item->hasMax();
        rule.minValue = item->stdMin();
        rule.maxValue = item->stdMax();
        result.modelStandards.append(rule);
    }
    qDeleteAll(modelStandards);

    const auto defaults = TemplateMetricRepo::findAllDefinitions();
    for (const auto *item : defaults) {
        if (!item->status() || (!item->hasMin() && !item->hasMax()))
            continue;
        RelayMetricRule rule;
        rule.itemBit = item->itemBit();
        rule.unit = item->unit();
        rule.hasMin = item->hasMin();
        rule.hasMax = item->hasMax();
        rule.minValue = item->stdMin();
        rule.maxValue = item->stdMax();
        result.defaultStandards.append(rule);
    }
    qDeleteAll(defaults);

    *snapshot = result;
    return true;
}
