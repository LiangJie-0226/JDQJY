/**
 * @file RelayTestProfileService.cpp
 * @brief RelayTestProfileService 实现：目录组装、配置快照解析与 TCGL XML 严格校验。
 *
 * 校验策略为严格模式：未登记属性、未知动作、owner 不匹配、
 * 步骤号不连续、参数引用越界等均视为案例配置错误并给出中文提示。
 */
#include "RelayTestProfileService.h"

#include "service/RelayTestDebugConfig.h"

#include "model/RelayTemplate.h"
#include "model/TemplateItemConfig.h"
#include "model/TestCase.h"
#include "persist/Repository/TemplateCaseLinkRepo.h"
#include "persist/Repository/TemplateMetricRepo.h"
#include "persist/Repository/TemplateRepo.h"
#include "persist/Repository/TestCaseRepo.h"

#include <QDomDocument>
#include <QSet>
#include <QtMath>

#include <limits>

namespace {

/** @brief 将额定电压转换为工作台显示文本。 */
QString voltageText(double value)
{
    return QStringLiteral("DC%1V").arg(value, 0, 'f', qFuzzyCompare(value, qRound(value)) ? 0 : 1);
}

/** @brief 生成线圈阻抗范围显示文本。 */
QString coilText(const RelayTemplate *relay)
{
    if (!relay)
        return QStringLiteral("—");
    return QStringLiteral("%1~%2 Ω")
        .arg(relay->coilRMin(), 0, 'f', 0)
        .arg(relay->coilRMax(), 0, 'f', 0);
}

/** @brief 读取必填的有符号32位XML属性。 */
bool readInt32(const QDomElement &element,
               const QString &name,
               qint32 *value,
               QString *error)
{
    bool ok = false;
    const qlonglong parsed = element.attribute(name).toLongLong(&ok);
    if (!ok || parsed < std::numeric_limits<qint32>::min()
        || parsed > std::numeric_limits<qint32>::max()) {
        if (error)
            *error = QStringLiteral("测试案例规则缺少或错误：%1").arg(name);
        return false;
    }
    *value = static_cast<qint32>(parsed);
    return true;
}

/** @brief 读取必填的无符号32位XML属性。 */
bool readUInt32(const QDomElement &element,
                const QString &name,
                quint32 *value,
                QString *error)
{
    bool ok = false;
    const qulonglong parsed = element.attribute(name).toULongLong(&ok);
    if (!ok || parsed > std::numeric_limits<quint32>::max()) {
        if (error)
            *error = QStringLiteral("测试案例规则缺少或错误：%1").arg(name);
        return false;
    }
    *value = static_cast<quint32>(parsed);
    return true;
}

/** @brief 拒绝当前节点中未登记的XML属性，避免拼写错误被静默忽略。 */
bool validateAttributes(const QDomElement &element,
                        const QSet<QString> &allowed,
                        const QString &context,
                        QString *error)
{
    const QDomNamedNodeMap attributes = element.attributes();
    for (int index = 0; index < attributes.count(); ++index) {
        const QString name = attributes.item(index).nodeName();
        if (!allowed.contains(name)) {
            if (error)
                *error = QStringLiteral("%1包含不支持的属性：%2").arg(context, name);
            return false;
        }
    }
    return true;
}

/** @brief 将Workflow中的一个Step解析为受控执行步骤。 */
bool parseWorkflowStep(const QDomElement &element,
                       bool inCycle,
                       int expectedOrder,
                       const QSet<QString> &ruleSources,
                       RelayWorkflowStep *step,
                       QString *error)
{
    static const QSet<QString> allowedAttributes {
        QStringLiteral("order"), QStringLiteral("code"), QStringLiteral("owner"),
        QStringLiteral("state"), QStringLiteral("action"), QStringLiteral("timestamp"),
        QStringLiteral("targetSource"), QStringLiteral("voltageSource"),
        QStringLiteral("startSource"), QStringLiteral("stepSource"),
        QStringLiteral("maxSource"), QStringLiteral("formula")
    };
    static const QMap<QString, QString> actionOwners {
        {QStringLiteral("SAFE_CHECK"), QStringLiteral("MCU")},
        {QStringLiteral("SET_POWER"), QStringLiteral("Qt")},
        {QStringLiteral("ARM_ACQUISITION"), QStringLiteral("MCU")},
        {QStringLiteral("SET_K0"), QStringLiteral("MCU")},
        {QStringLiteral("SET_NMOS"), QStringLiteral("MCU")},
        {QStringLiteral("MEASURE_METRICS"), QStringLiteral("MCU")},
        {QStringLiteral("LOOP_STEP_VOLTAGE"), QStringLiteral("Qt+MCU")},
        {QStringLiteral("CAPTURE_PICKUP_VOLTAGE"), QStringLiteral("MCU")},
        {QStringLiteral("CAPTURE_RELEASE_VOLTAGE"), QStringLiteral("MCU")},
        {QStringLiteral("CALCULATE_HOLD_VOLTAGE"), QStringLiteral("MCU")},
        {QStringLiteral("MEASURE_PICKUP"), QStringLiteral("MCU")},
        {QStringLiteral("MEASURE_RELEASE"), QStringLiteral("MCU")},
        {QStringLiteral("SAFE_FINISH"), QStringLiteral("Qt+MCU")}
    };

    // ===== 属性白名单与步骤号连续性校验 =====
    if (!step || !validateAttributes(element, allowedAttributes, QStringLiteral("Workflow/Step"), error))
        return false;

    bool orderOk = false;
    const int order = element.attribute(QStringLiteral("order")).toInt(&orderOk);
    if (!orderOk || order != expectedOrder) {
        if (error)
            *error = QStringLiteral("Workflow步骤号必须连续，期望%1，实际%2")
                         .arg(expectedOrder).arg(element.attribute(QStringLiteral("order")));
        return false;
    }

    // ===== 解析基本字段，校验动作已登记且 owner 匹配 =====
    RelayWorkflowStep parsed;
    parsed.order = order;
    parsed.code = element.attribute(QStringLiteral("code")).trimmed().toUpper();
    parsed.owner = element.attribute(QStringLiteral("owner")).trimmed();
    parsed.inCycle = inCycle;
    parsed.action = element.attribute(QStringLiteral("action")).trimmed();

    const auto owner = actionOwners.constFind(parsed.code);
    if (owner == actionOwners.cend()) {
        if (error)
            *error = QStringLiteral("Workflow步骤%1使用未知动作：%2").arg(order).arg(parsed.code);
        return false;
    }
    if (parsed.owner != owner.value()) {
        if (error)
            *error = QStringLiteral("Workflow步骤%1动作%2的owner必须为%3")
                         .arg(order).arg(parsed.code, owner.value());
        return false;
    }

    // ===== 开关类动作的 state 校验（仅 SET_K0/SET_NMOS 允许且必填 0/1） =====
    const bool switchAction = parsed.code == QStringLiteral("SET_K0")
                              || parsed.code == QStringLiteral("SET_NMOS");
    if (switchAction) {
        bool stateOk = false;
        parsed.state = element.attribute(QStringLiteral("state")).toInt(&stateOk);
        if (!stateOk || (parsed.state != 0 && parsed.state != 1)) {
            if (error)
                *error = QStringLiteral("Workflow步骤%1的state必须是0或1").arg(order);
            return false;
        }
    } else if (element.hasAttribute(QStringLiteral("state"))) {
        if (error)
            *error = QStringLiteral("Workflow步骤%1的动作%2不允许state属性")
                         .arg(order).arg(parsed.code);
        return false;
    }

    // ===== 收集附加参数，*Source 引用必须存在于当前模式的规则参数集中 =====
    const QStringList parameterNames {
        QStringLiteral("timestamp"), QStringLiteral("targetSource"),
        QStringLiteral("voltageSource"), QStringLiteral("startSource"),
        QStringLiteral("stepSource"), QStringLiteral("maxSource"),
        QStringLiteral("formula")
    };
    for (const QString &name : parameterNames) {
        if (!element.hasAttribute(name))
            continue;
        const QString value = element.attribute(name).trimmed();
        if (value.isEmpty()) {
            if (error)
                *error = QStringLiteral("Workflow步骤%1的%2不能为空").arg(order).arg(name);
            return false;
        }
        if (name.endsWith(QStringLiteral("Source")) && !ruleSources.contains(value)) {
            if (error)
                *error = QStringLiteral("Workflow步骤%1引用了当前模式不存在的参数：%2")
                             .arg(order).arg(value);
            return false;
        }
        parsed.parameters.insert(name, value);
    }

    // ===== 动作特定的必填参数约束（电压源 / 循环三要素 / 保持电压公式） =====
    if (parsed.code == QStringLiteral("SET_POWER")
        && !parsed.parameters.contains(QStringLiteral("targetSource"))
        && !parsed.parameters.contains(QStringLiteral("voltageSource"))) {
        if (error)
            *error = QStringLiteral("SET_POWER步骤必须提供targetSource或voltageSource");
        return false;
    }
    if (parsed.code == QStringLiteral("LOOP_STEP_VOLTAGE")) {
        const bool complete = parsed.parameters.contains(QStringLiteral("startSource"))
                              && parsed.parameters.contains(QStringLiteral("stepSource"))
                              && parsed.parameters.contains(QStringLiteral("maxSource"));
        if (!complete) {
            if (error)
                *error = QStringLiteral("LOOP_STEP_VOLTAGE必须提供startSource、stepSource和maxSource");
            return false;
        }
    }
    if (parsed.code == QStringLiteral("CALCULATE_HOLD_VOLTAGE")
        && parsed.parameters.value(QStringLiteral("formula"))
               != QStringLiteral("lastStableBeforeRelease")) {
        if (error)
            *error = QStringLiteral("保持电压只允许使用已登记的降压末态公式");
        return false;
    }

    *step = parsed;
    return true;
}

} // namespace

RelayTestProfileService::RelayTestProfileService(QObject *parent)
    : QObject(parent)
{
}

/**
 * @brief 组装工作台型号目录：遍历全部启用型号，并收集各型号已关联的启用案例。
 */
QList<RelayModelOption> RelayTestProfileService::catalog(QString *error) const
{
    QList<RelayModelOption> result;
    const auto relays = TemplateRepo::findAllEnabled();
    for (RelayTemplate *relay : relays) {
        if (!relay || relay->recordStatus() != RecordStatus::Active)
            continue;

        RelayModelOption option;
        option.id = relay->id();
        option.code = relay->code();
        option.modelName = relay->modelName();
        option.voltageText = voltageText(relay->ratedVoltage());
        option.ratedVoltage = relay->ratedVoltage();
        option.coilText = coilText(relay);
        option.contactGroups = relay->contactGroups();

        // ===== 收集该型号已关联的启用案例 =====
        const QList<int> linkedIds = TemplateCaseLinkRepo::findCaseIds(relay->id());
        for (int caseId : linkedIds) {
            TestCase *testCase = TestCaseRepo::findById(caseId);
            if (!testCase)
                continue;
            if (testCase->recordStatus() == RecordStatus::Active) {
                RelayTestCaseOption caseOption;
                caseOption.id = testCase->id();
                caseOption.name = testCase->name();
                caseOption.version = testCase->version();
                option.cases.append(caseOption);
            }
            delete testCase;
        }

        /* 型号选择必须以型号库为准。没有关联案例的型号仍需出现在工作台，
         * 由配置解析阶段明确提示用户补充案例，同时禁止启动试验。 */
        result.append(option);
    }
    qDeleteAll(relays);

    if (result.isEmpty() && error)
        *error = QStringLiteral("型号库中没有启用的继电器型号");
    return result;
}

/**
 * @brief 解析任务配置快照：校验型号/案例状态与关联关系，解析案例 XML，
 *        并将关联案例选择的指标与型号指标配置逐项匹配，全部通过后输出快照。
 */
bool RelayTestProfileService::resolve(int templateId,
                                      int testCaseId,
                                      RelayTestProfile *profile,
                                      QString *error) const
{
    // ===== 入参与型号有效性校验 =====
    if (!profile) {
        if (error)
            *error = QStringLiteral("任务配置输出对象为空");
        return false;
    }
    *profile = RelayTestProfile{};

    RelayTemplate *relay = TemplateRepo::findById(templateId);
    if (!relay || relay->recordStatus() != RecordStatus::Active) {
        delete relay;
        if (error)
            *error = QStringLiteral("所选继电器型号不存在或已停用");
        return false;
    }

    // ===== 案例关联关系与案例状态校验 =====
    const QList<int> linkedCaseIds = TemplateCaseLinkRepo::findCaseIds(templateId);
    const QSet<int> linkedCases(linkedCaseIds.cbegin(), linkedCaseIds.cend());
    if (!linkedCases.contains(testCaseId)) {
        delete relay;
        if (error)
            *error = QStringLiteral("所选测试案例未关联到当前继电器型号");
        return false;
    }

    TestCase *testCase = TestCaseRepo::findById(testCaseId);
    if (!testCase || testCase->recordStatus() != RecordStatus::Active) {
        delete testCase;
        delete relay;
        if (error)
            *error = QStringLiteral("所选测试案例不存在或已停用");
        return false;
    }

    // ===== 解析案例 XML（TCGL）并核对 scope 包含当前型号编码 =====
    QString caseScope;
    RelayCaseRule caseRule;
    RelayWorkflow workflow;
    if (!parseCaseDefinition(testCase->xmlContent(),
                             &caseScope,
                             &caseRule,
                             &workflow,
                             error)) {
        delete testCase;
        delete relay;
        return false;
    }

    /* 联调开关启用时，仅覆盖步进升压模式；额定和老化模式仍严格使用XML参数。 */
    if (caseRule.mode == RelayCaseRule::Mode::StepUp
        && RelayTestDebugConfig::kStepVoltageOverrideEnabled) {
        caseRule.startVoltageMv = RelayTestDebugConfig::kStepStartVoltageMv;
        caseRule.maxVoltageMv = RelayTestDebugConfig::kStepEndVoltageMv;
        caseRule.stepVoltageMv = RelayTestDebugConfig::kStepIncrementVoltageMv;
    }
    QStringList applicableModels;
    for (const QString &scopeItem : caseScope.split(',', Qt::SkipEmptyParts)) {
        const QString modelCode = scopeItem.trimmed();
        if (!modelCode.isEmpty())
            applicableModels.append(modelCode);
    }
    if (!applicableModels.contains(relay->code())) {
        delete testCase;
        delete relay;
        if (error)
            *error = QStringLiteral("测试案例scope=%1不包含继电器型号%2")
                         .arg(caseScope, relay->code());
        return false;
    }

    // ===== 读取关联案例选择的指标（为空说明尚未配置） =====
    const auto caseMetrics = TemplateCaseLinkRepo::findMetricSelections(
        templateId, testCaseId);
    if (caseMetrics.isEmpty()) {
        delete testCase;
        delete relay;
        if (error)
            *error = QStringLiteral("当前型号与案例尚未选择测试指标");
        return false;
    }

    RelayTestProfile resolved;
    resolved.templateId = relay->id();
    resolved.templateCode = relay->code();
    resolved.templateName = relay->modelName();
    resolved.testCaseId = testCase->id();
    resolved.testCaseName = testCase->name();
    resolved.testCaseVersion = testCase->version();
    resolved.contactGroups = relay->contactGroups();
    resolved.caseRule = caseRule;
    resolved.workflow = workflow;

    // ===== 汇总请求指标（key = itemBit:channel），同步累积案例指标掩码 =====
    QMap<QString, TemplateCaseMetricSelection> requestedMetrics;
    for (const auto &selection : caseMetrics) {
        const QString channel = selection.channel.trimmed().toUpper();
        const QString key = QStringLiteral("%1:%2").arg(selection.itemBit).arg(channel);
        requestedMetrics.insert(key, selection);
        resolved.caseRule.metricMask |= static_cast<quint16>(1U << selection.itemBit);
    }
    QSet<QString> matchedMetrics;

    // ===== 遍历型号指标配置，与请求指标逐项匹配并校验（位号/启用/名称/上下限） =====
    const auto itemConfigs = TemplateMetricRepo::findByTemplate(templateId);
    for (TemplateItemConfig *item : itemConfigs) {
        if (!item)
            continue;
        if (item->itemBit() < 0 || item->itemBit() > 15) {
            qDeleteAll(itemConfigs);
            delete testCase;
            delete relay;
            if (error)
                *error = QStringLiteral("测试指标位编号超出协议范围");
            return false;
        }
        const QString channel = item->channel().trimmed().toUpper();
        const QString key = QStringLiteral("%1:%2").arg(item->itemBit()).arg(channel);
        const auto selection = requestedMetrics.constFind(key);
        if (selection == requestedMetrics.cend())
            continue;
        if (!item->enabled()) {
            qDeleteAll(itemConfigs);
            delete testCase;
            delete relay;
            if (error)
                *error = QStringLiteral("关联案例选择的指标%1[%2]已在型号配置中停用")
                             .arg(selection->name, channel.isEmpty() ? QStringLiteral("通用") : channel);
            return false;
        }
        if (item->itemName().trimmed() != selection->name) {
            qDeleteAll(itemConfigs);
            delete testCase;
            delete relay;
            if (error)
                *error = QStringLiteral("关联指标bit%1名称%2与数据库名称%3不一致")
                             .arg(item->itemBit()).arg(selection->name, item->itemName());
            return false;
        }
        if (matchedMetrics.contains(key)) {
            qDeleteAll(itemConfigs);
            delete testCase;
            delete relay;
            if (error)
                *error = QStringLiteral("型号指标配置重复：bit%1 channel=%2")
                             .arg(item->itemBit()).arg(channel);
            return false;
        }
        if (item->hasMin() && item->hasMax() && item->stdMin() > item->stdMax()) {
            qDeleteAll(itemConfigs);
            delete testCase;
            delete relay;
            if (error)
                *error = QStringLiteral("指标%1的下限大于上限").arg(item->itemName());
            return false;
        }

        RelayMetricRule metric;
        metric.linkId = item->linkId();
        metric.itemBit = item->itemBit();
        metric.name = item->itemName();
        metric.channel = item->channel();
        metric.unit = item->unit();
        metric.description = item->description();
        metric.hasMin = item->hasMin();
        metric.hasMax = item->hasMax();
        metric.minValue = item->stdMin();
        metric.maxValue = item->stdMax();
        metric.required = item->required();
        resolved.metrics.append(metric);
        resolved.enabledMetricMask |= static_cast<quint16>(1U << item->itemBit());
        if (item->required())
            resolved.requiredMetricMask |= static_cast<quint16>(1U << item->itemBit());
        matchedMetrics.insert(key);
    }
    qDeleteAll(itemConfigs);
    delete testCase;
    delete relay;

    // ===== 完整性与内置参数最终校验：缺失指标、掩码一致性、保护电流、步进电压 =====
    if (matchedMetrics.size() != requestedMetrics.size()) {
        QStringList missing;
        for (auto it = requestedMetrics.cbegin(); it != requestedMetrics.cend(); ++it) {
            if (!matchedMetrics.contains(it.key()))
                missing.append(it.key());
        }
        if (error)
            *error = QStringLiteral("关联案例选择的指标在型号配置中不存在：%1")
                         .arg(missing.join(','));
        return false;
    }
    if (resolved.metrics.isEmpty()) {
        if (error)
            *error = QStringLiteral("当前型号没有启用任何测试指标");
        return false;
    }
    if ((resolved.requiredMetricMask & ~resolved.enabledMetricMask) != 0U) {
        if (error)
            *error = QStringLiteral("必测指标必须同时处于启用状态");
        return false;
    }
    if (resolved.caseRule.currentLimitUa < 0) {
        if (error)
            *error = QStringLiteral("系统电流保护值不能为负数");
        return false;
    }
    if (resolved.caseRule.mode == RelayCaseRule::Mode::StepUp
        && (resolved.caseRule.startVoltageMv < 0
            || resolved.caseRule.maxVoltageMv > 300000
            || resolved.caseRule.stepVoltageMv <= 0
            || resolved.caseRule.startVoltageMv >= resolved.caseRule.maxVoltageMv
            || resolved.caseRule.stepVoltageMv
                   > resolved.caseRule.maxVoltageMv - resolved.caseRule.startVoltageMv)) {
        if (error)
            *error = QStringLiteral(
                "步进升压参数不合法：要求0<=起始电压<结束电压<=300V，且步长不超过电压范围");
        return false;
    }

    *profile = resolved;
    return true;
}

/**
 * @brief 解析并严格校验案例 TCGL XML：根节点/版本、Header.scope、RelayTestRule
 *        模式与电压参数、Workflow 执行计划（含 AGING Cycle）、SafetyFinalize 安全顺序。
 */
bool RelayTestProfileService::parseCaseDefinition(
    const QString &xml,
    QString *scope,
    RelayCaseRule *rule,
    RelayWorkflow *workflow,
    QString *error)
{
    // ===== 入参校验与输出复位 =====
    if (error)
        error->clear();
    if (!scope || !rule || !workflow || xml.trimmed().isEmpty()) {
        if (error)
            *error = QStringLiteral("测试案例尚未配置TCGL执行规则");
        return false;
    }

    *scope = QString();
    *rule = RelayCaseRule{};
    *workflow = RelayWorkflow{};

    // ===== XML 语法解析与根节点/schemaVersion 校验（不再支持旧 Metrics 节点） =====
    QDomDocument document;
    const QDomDocument::ParseResult parseResult = document.setContent(xml);
    if (!parseResult) {
        if (error)
            *error = QStringLiteral("测试案例XML错误（%1:%2）：%3")
                         .arg(parseResult.errorLine)
                         .arg(parseResult.errorColumn)
                         .arg(parseResult.errorMessage);
        return false;
    }

    const QDomElement root = document.documentElement();
    if (root.tagName() != QStringLiteral("TCGL")) {
        if (error)
            *error = QStringLiteral("测试案例XML根节点必须是TCGL");
        return false;
    }
    if (!validateAttributes(root,
                            {QStringLiteral("schemaVersion")},
                            QStringLiteral("TCGL"),
                            error)
        || root.attribute(QStringLiteral("schemaVersion")) != QStringLiteral("1.0")) {
        if (error && error->isEmpty())
            *error = QStringLiteral("TCGL.schemaVersion必须为1.0");
        return false;
    }
    if (!root.firstChildElement(QStringLiteral("Metrics")).isNull()) {
        if (error) {
            *error = QStringLiteral(
                "测试案例XML不再支持Metrics；请在型号的关联案例中选择指标");
        }
        return false;
    }

    // ===== Header：提取 scope 型号编码 =====
    const QDomElement headerElement = root.firstChildElement(QStringLiteral("Header"));
    *scope = headerElement.attribute(QStringLiteral("scope")).trimmed();
    if (headerElement.isNull() || scope->isEmpty()) {
        if (error)
            *error = QStringLiteral("测试案例Header缺少scope型号编码");
        return false;
    }

    // ===== RelayTestRule：识别模式并确定各模式允许的属性和可引用参数源 =====
    const QDomElement ruleElement = root.firstChildElement(QStringLiteral("RelayTestRule"));
    if (ruleElement.isNull()) {
        if (error)
            *error = QStringLiteral("测试案例缺少RelayTestRule执行规则节点");
        return false;
    }

    RelayCaseRule parsed;
    parsed.startVoltageMv = 0;
    parsed.maxVoltageMv = 0;
    parsed.stepVoltageMv = 0;
    parsed.ratedVoltageMv = 0;
    parsed.cycleCount = 1;
    parsed.metricMask = 0;

    const QString mode = ruleElement.attribute(QStringLiteral("mode")).trimmed().toUpper();
    QSet<QString> ruleSources;
    QSet<QString> allowedRuleAttributes {QStringLiteral("mode")};
    if (mode == QStringLiteral("STEP_UP")) {
        parsed.mode = RelayCaseRule::Mode::StepUp;
        allowedRuleAttributes.unite({QStringLiteral("startVoltageMv"),
                                     QStringLiteral("maxVoltageMv"),
                                     QStringLiteral("stepVoltageMv")});
        ruleSources.unite({QStringLiteral("startVoltageMv"),
                           QStringLiteral("maxVoltageMv"),
                           QStringLiteral("stepVoltageMv")});
    } else if (mode == QStringLiteral("RATED")) {
        parsed.mode = RelayCaseRule::Mode::Rated;
        allowedRuleAttributes.insert(QStringLiteral("ratedVoltageMv"));
        ruleSources.insert(QStringLiteral("ratedVoltageMv"));
    } else if (mode == QStringLiteral("AGING")) {
        parsed.mode = RelayCaseRule::Mode::Aging;
        allowedRuleAttributes.unite({QStringLiteral("ratedVoltageMv"),
                                     QStringLiteral("cycleCount"),
                                     QStringLiteral("cycleDelayMs")});
        ruleSources.unite({QStringLiteral("ratedVoltageMv"),
                           QStringLiteral("cycleCount")});
    } else {
        if (error)
            *error = QStringLiteral("测试案例规则mode必须是STEP_UP、RATED或AGING");
        return false;
    }
    if (!validateAttributes(ruleElement,
                            allowedRuleAttributes,
                            QStringLiteral("RelayTestRule[%1]").arg(mode),
                            error)) {
        return false;
    }

    // ===== 按模式读取并校验电压参数（步进三要素 / 额定电压） =====
    if (parsed.mode == RelayCaseRule::Mode::StepUp) {
        if (!readInt32(ruleElement, QStringLiteral("startVoltageMv"), &parsed.startVoltageMv, error)
            || !readInt32(ruleElement, QStringLiteral("maxVoltageMv"), &parsed.maxVoltageMv, error)
            || !readInt32(ruleElement, QStringLiteral("stepVoltageMv"), &parsed.stepVoltageMv, error)) {
            return false;
        }
        if (parsed.startVoltageMv < 0 || parsed.maxVoltageMv <= parsed.startVoltageMv
            || parsed.stepVoltageMv <= 0
            || parsed.stepVoltageMv > parsed.maxVoltageMv - parsed.startVoltageMv) {
            if (error)
                *error = QStringLiteral("步进测试的起始电压、最高电压或步长不合法");
            return false;
        }
    } else {
        if (!readInt32(ruleElement,
                       QStringLiteral("ratedVoltageMv"),
                       &parsed.ratedVoltageMv,
                       error)
            || parsed.ratedVoltageMv <= 0) {
            if (error && error->isEmpty())
                *error = QStringLiteral("固定电压测试的ratedVoltageMv必须大于0");
            return false;
        }
    }

    // ===== 老化模式：cycleCount 必须为 1~65535，cycleDelayMs 可选（缺省500ms） =====
    if (parsed.mode == RelayCaseRule::Mode::Aging) {
        quint32 cycleCount = 0;
        if (!readUInt32(ruleElement, QStringLiteral("cycleCount"), &cycleCount, error)
            || cycleCount == 0 || cycleCount > std::numeric_limits<quint16>::max()) {
            if (cycleCount > std::numeric_limits<quint16>::max() && error)
                *error = QStringLiteral("老化测试cycleCount必须在1至65535之间");
            return false;
        }
        parsed.cycleCount = static_cast<quint16>(cycleCount);
        // cycleDelayMs 为兼容旧用例的可选项，未配置时沿用500ms缺省值。
        if (ruleElement.hasAttribute(QStringLiteral("cycleDelayMs"))) {
            quint32 cycleDelayMs = 0;
            if (!readUInt32(ruleElement, QStringLiteral("cycleDelayMs"), &cycleDelayMs, error)
                || cycleDelayMs > 3600000U) {
                if (error && error->isEmpty())
                    *error = QStringLiteral("老化测试cycleDelayMs必须在0至3600000之间");
                return false;
            }
            parsed.cycleDelayMs = cycleDelayMs;
        }
    }

    // ===== Workflow：mode 须与规则一致，逐步解析 Step/Cycle 执行计划 =====
    const QDomElement workflowElement = root.firstChildElement(QStringLiteral("Workflow"));
    if (workflowElement.isNull()
        || workflowElement.attribute(QStringLiteral("mode")).trimmed().toUpper() != mode) {
        if (error)
            *error = QStringLiteral("Workflow.mode必须与RelayTestRule.mode一致");
        return false;
    }
    if (!validateAttributes(workflowElement,
                            {QStringLiteral("mode")},
                            QStringLiteral("Workflow"),
                            error)) {
        return false;
    }

    RelayWorkflow parsedWorkflow;
    parsedWorkflow.mode = mode;
    int expectedOrder = 1;
    for (QDomNode node = workflowElement.firstChild(); !node.isNull(); node = node.nextSibling()) {
        if (!node.isElement())
            continue;
        const QDomElement element = node.toElement();
        if (element.tagName() == QStringLiteral("Step")) {
            RelayWorkflowStep step;
            if (!parseWorkflowStep(element,
                                   false,
                                   expectedOrder,
                                   ruleSources,
                                   &step,
                                   error)) {
                return false;
            }
            parsedWorkflow.steps.append(step);
            ++expectedOrder;
            continue;
        }
        if (element.tagName() != QStringLiteral("Cycle")) {
            if (error)
                *error = QStringLiteral("Workflow只允许Step或Cycle节点");
            return false;
        }
        // ===== Cycle 节点：仅 AGING 允许且唯一，循环体禁止嵌套 =====
        if (parsed.mode != RelayCaseRule::Mode::Aging || parsedWorkflow.hasCycle) {
            if (error)
                *error = QStringLiteral("只有AGING允许且只允许一个Cycle节点");
            return false;
        }
        if (!validateAttributes(element,
                                {QStringLiteral("countSource")},
                                QStringLiteral("Workflow/Cycle"),
                                error)
            || element.attribute(QStringLiteral("countSource")) != QStringLiteral("cycleCount")) {
            if (error && error->isEmpty())
                *error = QStringLiteral("Cycle.countSource必须为cycleCount");
            return false;
        }

        parsedWorkflow.hasCycle = true;
        parsedWorkflow.cycleCountSource = QStringLiteral("cycleCount");
        parsedWorkflow.cycleFirstOrder = expectedOrder;
        for (QDomNode cycleNode = element.firstChild();
             !cycleNode.isNull();
             cycleNode = cycleNode.nextSibling()) {
            if (!cycleNode.isElement())
                continue;
            const QDomElement stepElement = cycleNode.toElement();
            if (stepElement.tagName() != QStringLiteral("Step")) {
                if (error)
                    *error = QStringLiteral("Cycle只允许直接包含Step，禁止嵌套循环");
                return false;
            }
            RelayWorkflowStep step;
            if (!parseWorkflowStep(stepElement,
                                   true,
                                   expectedOrder,
                                   ruleSources,
                                   &step,
                                   error)) {
                return false;
            }
            parsedWorkflow.steps.append(step);
            ++expectedOrder;
        }
        parsedWorkflow.cycleLastOrder = expectedOrder - 1;
        if (parsedWorkflow.cycleLastOrder < parsedWorkflow.cycleFirstOrder) {
            if (error)
                *error = QStringLiteral("Cycle循环体不能为空");
            return false;
        }
    }
    if (parsedWorkflow.steps.isEmpty()) {
        if (error)
            *error = QStringLiteral("Workflow至少需要一个Step");
        return false;
    }

    // ===== AGING 循环结构校验：必须为 SET_NMOS(1)/MEASURE_METRICS/SET_NMOS(0) 三步 =====
    if (parsed.mode == RelayCaseRule::Mode::Aging) {
        if (!parsedWorkflow.hasCycle
            || parsedWorkflow.cycleLastOrder - parsedWorkflow.cycleFirstOrder + 1 != 3) {
            if (error)
                *error = QStringLiteral("AGING必须包含由三个步骤组成的Cycle");
            return false;
        }
        const int offset = parsedWorkflow.cycleFirstOrder - 1;
        const RelayWorkflowStep &closeNmos = parsedWorkflow.steps.at(offset);
        const RelayWorkflowStep &measure = parsedWorkflow.steps.at(offset + 1);
        const RelayWorkflowStep &openNmos = parsedWorkflow.steps.at(offset + 2);
        if (closeNmos.code != QStringLiteral("SET_NMOS") || closeNmos.state != 1
            || measure.code != QStringLiteral("MEASURE_METRICS")
            || openNmos.code != QStringLiteral("SET_NMOS") || openNmos.state != 0) {
            if (error)
                *error = QStringLiteral("AGING循环必须是SET_NMOS(1)、MEASURE_METRICS、SET_NMOS(0)");
            return false;
        }
    } else if (parsedWorkflow.hasCycle) {
        if (error)
            *error = QStringLiteral("非AGING模式不允许Cycle");
        return false;
    }

    // ===== SafetyFinalize：安全收尾顺序必须与当前模式匹配 =====
    const QDomElement safetyElement = root.firstChildElement(QStringLiteral("SafetyFinalize"));
    const QString expectedSafety = parsed.mode == RelayCaseRule::Mode::StepUp
                                       ? QStringLiteral("NMOS_OFF,POWER_ZERO,K0_OFF")
                                       : QStringLiteral("NMOS_OFF,CONTACT_SOURCE_OFF,POWER_ZERO,K0_OFF");
    if (safetyElement.isNull()
        || !validateAttributes(safetyElement,
                               {QStringLiteral("order")},
                               QStringLiteral("SafetyFinalize"),
                               error)
        || safetyElement.attribute(QStringLiteral("order")) != expectedSafety) {
        if (error && error->isEmpty())
            *error = QStringLiteral("SafetyFinalize安全顺序与当前模式不一致");
        return false;
    }

    *rule = parsed;
    *workflow = parsedWorkflow;
    return true;
}
