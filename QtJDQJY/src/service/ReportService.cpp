/**
 * @file ReportService.cpp
 * @brief ReportService 实现：基于 sub_task / measure_record 生成报告。
 */
#include "ReportService.h"
#include "TaskMetricService.h"

#include "model/MeasureRecord.h"
#include "persist/Repository/MeasureRecordRepo.h"
#include "persist/Repository/SubTaskRepo.h"
#include "persist/Repository/SubTaskMetricRuleRepo.h"
#include "util/Settings.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QMarginsF>
#include <QPageLayout>
#include <QPageSize>
#include <QPrinter>
#include <QTextDocument>
#include <QVariantMap>

namespace {

/** @brief 报告表格内使用的空值文本。 */
QString dash()
{
    return QStringLiteral("—");
}

/** @brief 可选阈值格式化为“下限 ~ 上限”。 */
QString rangeText(const std::optional<double> &minimum,
                  const std::optional<double> &maximum)
{
    if (!minimum.has_value() && !maximum.has_value())
        return dash();
    const QString min = minimum.has_value()
        ? QString::number(minimum.value(), 'g', 8)
        : dash();
    const QString max = maximum.has_value()
        ? QString::number(maximum.value(), 'g', 8)
        : dash();
    return QStringLiteral("%1 ~ %2").arg(min, max);
}

/** @brief 把批次状态码映射为报告展示的任务状态文本。 */
QString taskStatusText(const QString &calibStatus)
{
    if (calibStatus == QStringLiteral("PENDING"))
        return QStringLiteral("待执行");
    if (calibStatus == QStringLiteral("RUNNING"))
        return QStringLiteral("执行中");
    if (calibStatus == QStringLiteral("COMPLETED"))
        return QStringLiteral("已完成");
    if (calibStatus == QStringLiteral("ABORTED"))
        return QStringLiteral("已中止");
    return dash();
}

} // namespace

static const char *s_htmlTemplate = R"templateStr(<!DOCTYPE html>
<html>
<head>
<meta charset="utf-8">
<style>
body { font-family: 'Microsoft YaHei', sans-serif; font-size: 12pt; color: #333; }
.header { text-align: center; border-bottom: 2px solid #2c3e50; padding-bottom: 10px; margin-bottom: 20px; }
.header h1 { font-size: 18pt; margin: 0; }
.header .sub { font-size: 10pt; color: #666; }
.section { margin: 15px 0; }
.section h2 { font-size: 14pt; color: #2c3e50; border-left: 4px solid #3498db; padding-left: 8px; }
table { width: 100%; border-collapse: collapse; margin: 10px 0; }
th, td { border: 1px solid #ddd; padding: 6px; text-align: center; }
th { background: #f2f2f2; font-weight: bold; }
.pass { color: #27ae60; font-weight: bold; }
.fail { color: #e74c3c; font-weight: bold; }
.pending { color: #7f8c8d; font-weight: bold; }
.sign { margin-top: 40px; }
.sign-table { width: 100%; border: none; margin-top: 20px; }
.sign-table td { border: none; text-align: left; padding: 8px 0; }
</style>
</head>
<body>
  <div class="header">
    <h1>{{companyName}}</h1>
    <p>继电器智能校验报告</p>
    <p class="sub">报告编号：{{reportId}}</p>
  </div>

  <div class="section">
    <h2>一、基本信息</h2>
    <table>
      <tr><td>任务号</td><td>{{taskNo}}</td><td>报告编号</td><td>{{reportId}}</td></tr>
      <tr><td>当前型号</td><td>{{modelName}}</td><td>执行时型号</td><td>{{modelSnapshot}}</td></tr>
      <tr><td>当前案例</td><td>{{testCase}}</td><td>执行时案例</td><td>{{testCaseSnapshot}}</td></tr>
      <tr><td>DUT SN</td><td>{{dutSn}}</td><td>槽位</td><td>{{slot}}</td></tr>
      <tr><td>操作员</td><td>{{operator}}</td><td>开始时间</td><td>{{startedAt}}</td></tr>
      <tr><td>结束时间</td><td>{{finishedAt}}</td><td>测试结论</td><td class="{{resultClass}}">{{overallResult}}</td></tr>
      <tr><td>任务状态</td><td colspan="3" class="pending">{{taskStatus}}</td></tr>
      <tr><td>计划轮次</td><td>{{plannedCycles}}</td><td>完成轮次</td><td>{{completedCycles}}</td></tr>
      <tr><td>合格轮次</td><td>{{passCycles}}</td><td>不合格轮次</td><td>{{failCycles}}</td></tr>
    </table>
  </div>

  <div class="section">
    <h2>二、执行时判定依据</h2>
    <table>
      <tr><th>指标</th><th>通道</th><th>单位</th><th>标准范围</th><th>属性</th></tr>
      {{ruleRows}}
    </table>
  </div>

  <div class="section">
    <h2>三、测量明细</h2>
    <table>
      <tr><th>指标</th><th>通道</th><th>轮次</th><th>实测值</th><th>标准范围</th><th>判定</th></tr>
      {{measureRows}}
    </table>
  </div>

  <div class="section">
    <h2>四、签章区</h2>
    <table class="sign-table">
      <tr><td>测试员：___________</td><td style="text-align:right;">日期：___________</td></tr>
      <tr><td>审核员：___________</td><td style="text-align:right;">日期：___________</td></tr>
    </table>
  </div>
</body>
</html>
)templateStr";

ReportService::ReportService(QObject *parent)
    : QObject(parent)
{
}

QString ReportService::loadTemplate()
{
    return QString::fromUtf8(s_htmlTemplate);
}

QString ReportService::renderTemplate(const QString &tmpl,
                                      const QVariantMap &data)
{
    QString html = tmpl;
    for (auto it = data.cbegin(); it != data.cend(); ++it)
        html.replace(QStringLiteral("{{%1}}").arg(it.key()),
                     it.value().toString());
    return html;
}

QString ReportService::generateHtml(const QString &subTaskId)
{
    if (subTaskId.isEmpty())
        return {};

    SubTaskHistoryRow row;
    if (!SubTaskRepo::findHistoryById(subTaskId, &row))
        return {};

    const QList<MeasureRecord> records =
        MeasureRecordRepo::findBySubTask(subTaskId);
    const QList<SubTaskMetricRuleRow> rules =
        SubTaskMetricRuleRepo::findBySubTask(subTaskId);

    TaskMetricSnapshot snapshot;
    TaskMetricService().load(subTaskId, &snapshot);
    const auto displayRange = [&snapshot](int bit, const QString &channel, const QString &unit, int linkId,
                                         const std::optional<double> &minimum, const std::optional<double> &maximum) {
        if (minimum || maximum)
            return rangeText(minimum, maximum);
        const auto bounds = [](const RelayMetricRule &rule) {
            return rangeText(rule.hasMin ? std::optional<double>{rule.minValue} : std::nullopt,
                             rule.hasMax ? std::optional<double>{rule.maxValue} : std::nullopt);
        };
        if (const auto *rule = matchingStandard(snapshot.profile.metrics, bit, channel, unit, linkId))
            return bounds(*rule);
        if (const auto *rule = matchingStandard(snapshot.modelStandards, bit, channel, unit, -1))
            return bounds(*rule) + QStringLiteral("（当前型号指标库参考）");
        if (const auto *rule = matchingStandard(snapshot.defaultStandards, bit, channel, unit, -1))
            return bounds(*rule) + QStringLiteral("（指标库默认参考）");
        return dash();
    };

    QString ruleRows;
    if (rules.isEmpty()) {
        ruleRows = QStringLiteral(
            "<tr><td colspan=\"5\">旧任务未保存判定规则快照</td></tr>");
    } else {
        for (const SubTaskMetricRuleRow &rule : rules) {
            ruleRows += QStringLiteral(
                "<tr><td>%1</td><td>%2</td><td>%3</td><td>%4</td><td>%5</td></tr>")
                            .arg(rule.itemName.toHtmlEscaped(),
                                 rule.channel.isEmpty() ? dash() : rule.channel.toHtmlEscaped(),
                                 rule.unit.isEmpty() ? dash() : rule.unit.toHtmlEscaped(),
                                 displayRange(rule.itemBit, rule.channel, rule.unit, rule.templateLinkId,
                                              rule.minimum, rule.maximum).toHtmlEscaped(),
                                 rule.required ? QStringLiteral("必测")
                                               : QStringLiteral("选测"));
        }
    }

    QString measureRows;
    if (records.isEmpty()) {
        measureRows = QStringLiteral(
            "<tr><td colspan=\"6\">无测量数据</td></tr>");
    } else {
        for (const MeasureRecord &record : records) {
            const QString value = record.valid()
                ? QStringLiteral("%1 %2").arg(
                      QString::number(record.value(), 'g', 8),
                      record.unit().toHtmlEscaped())
                : QStringLiteral("无效");
            const QString channel = record.channel().isEmpty()
                ? dash() : record.channel().toHtmlEscaped();
            const QString result = testOutcomeToText(record.outcome());
            const QString resultClass = result == QStringLiteral("PASS")
                ? QStringLiteral("pass") : QStringLiteral("fail");
            measureRows += QStringLiteral(
                "<tr><td>%1</td><td>%2</td><td>%3</td><td>%4</td><td>%5</td>"
                "<td class=\"%6\">%7</td></tr>")
                               .arg(record.itemName().toHtmlEscaped(),
                                    channel,
                                    QString::number(record.cycleNo()),
                                    value,
                                    displayRange(record.itemBit(), record.channel(), record.unit(), record.templateLinkId(),
                                                 record.minimum(), record.maximum()).toHtmlEscaped(),
                                    resultClass,
                                    result);
        }
    }

    QVariantMap data;
    data[QStringLiteral("companyName")] =
        Settings::instance()->value(QStringLiteral("company/name"),
                                    QStringLiteral("某某科技有限公司"))
            .toString();
    data[QStringLiteral("reportId")] = row.reportNo.isEmpty()
        ? dash() : row.reportNo.toHtmlEscaped();
    data[QStringLiteral("taskNo")] = row.taskNo.isEmpty()
        ? dash() : row.taskNo.toHtmlEscaped();
    const QString currentModel = QStringLiteral("%1 %2")
        .arg(row.modelCode, row.modelName).trimmed();
    QString executedModel = QStringLiteral("%1 %2")
        .arg(row.modelCodeSnapshot, row.modelNameSnapshot).trimmed();
    if (executedModel.isEmpty())
        executedModel = row.relayModel;
    data[QStringLiteral("modelName")] = currentModel.isEmpty()
        ? dash() : currentModel.toHtmlEscaped();
    data[QStringLiteral("modelSnapshot")] = executedModel.isEmpty()
        ? dash() : executedModel.toHtmlEscaped();
    const QString currentCase = row.testCaseName.isEmpty()
        ? QString() : QStringLiteral("%1 v%2").arg(row.testCaseName, row.testCaseVersion);
    const QString executedCase = row.testCaseNameSnapshot.isEmpty()
        ? QString() : QStringLiteral("%1 v%2")
                          .arg(row.testCaseNameSnapshot, row.testCaseVersionSnapshot);
    data[QStringLiteral("testCase")] = currentCase.isEmpty()
        ? dash() : currentCase.toHtmlEscaped();
    data[QStringLiteral("testCaseSnapshot")] = executedCase.isEmpty()
        ? dash() : executedCase.toHtmlEscaped();
    data[QStringLiteral("dutSn")] = row.relaySn.isEmpty()
        ? dash() : row.relaySn.toHtmlEscaped();
    data[QStringLiteral("slot")] = row.slot >= 0
        ? QStringLiteral("工位#%1").arg(row.slot + 1) : dash();
    data[QStringLiteral("operator")] = row.operatorName.isEmpty()
        ? dash() : row.operatorName.toHtmlEscaped();
    data[QStringLiteral("startedAt")] = row.startedAt.isValid()
        ? row.startedAt.toString(QStringLiteral("yyyy-MM-dd hh:mm:ss"))
        : dash();
    data[QStringLiteral("finishedAt")] = row.finishedAt.isValid()
        ? row.finishedAt.toString(QStringLiteral("yyyy-MM-dd hh:mm:ss"))
        : dash();
    data[QStringLiteral("overallResult")] = row.result.isEmpty()
        ? QStringLiteral("PENDING") : row.result;
    data[QStringLiteral("resultClass")] =
        row.result == QStringLiteral("PASS")
            ? QStringLiteral("pass")
            : (row.result == QStringLiteral("PENDING") || row.result.isEmpty()
                   ? QStringLiteral("pending") : QStringLiteral("fail"));
    /* 任务状态取批次生命周期（待执行/执行中/已完成/已中止），与单槽判定结果互补。 */
    data[QStringLiteral("taskStatus")] = taskStatusText(row.calibStatus);
    data[QStringLiteral("plannedCycles")] = QString::number(row.plannedCycleCount);
    data[QStringLiteral("completedCycles")] = QString::number(row.completedCycleCount);
    data[QStringLiteral("passCycles")] = QString::number(row.passCount);
    data[QStringLiteral("failCycles")] = QString::number(row.failCount);
    data[QStringLiteral("ruleRows")] = ruleRows;
    data[QStringLiteral("measureRows")] = measureRows;

    return renderTemplate(loadTemplate(), data);
}

bool ReportService::exportPdf(const QString &subTaskId,
                              const QString &outputPath)
{
    const QString html = generateHtml(subTaskId);
    if (html.isEmpty())
        return false;

    const QFileInfo info(outputPath);
    QDir().mkpath(info.absolutePath());

    QTextDocument document;
    document.setHtml(html);

    QPrinter printer(QPrinter::PrinterResolution);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setOutputFileName(outputPath);
    printer.setPageSize(QPageSize(QPageSize::A4));
    printer.setPageMargins(QMarginsF(15, 15, 15, 15),
                           QPageLayout::Millimeter);
    document.print(&printer);
    return QFileInfo::exists(outputPath);
}
