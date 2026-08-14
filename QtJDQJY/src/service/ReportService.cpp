/**
 * @file ReportService.cpp
 * @brief ReportService 实现：基于 sub_task / measure_record 生成报告。
 */
#include "ReportService.h"

#include "model/MeasureRecord.h"
#include "persist/Repository/MeasureRecordRepo.h"
#include "persist/Repository/SubTaskRepo.h"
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
      <tr><td>任务号</td><td>{{taskNo}}</td><td>被测型号</td><td>{{modelName}}</td></tr>
      <tr><td>DUT SN</td><td>{{dutSn}}</td><td>槽位</td><td>{{slot}}</td></tr>
      <tr><td>操作员</td><td>{{operator}}</td><td>开始时间</td><td>{{startedAt}}</td></tr>
      <tr><td>结束时间</td><td>{{finishedAt}}</td><td>测试结论</td><td class="{{resultClass}}">{{overallResult}}</td></tr>
    </table>
  </div>

  <div class="section">
    <h2>二、测量明细</h2>
    <table>
      <tr><th>指标</th><th>通道</th><th>轮次</th><th>实测值</th><th>标准范围</th><th>判定</th></tr>
      {{measureRows}}
    </table>
  </div>

  <div class="section">
    <h2>三、签章区</h2>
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

QString ReportService::generateReportId()
{
    const QDateTime now = QDateTime::currentDateTime();
    return QStringLiteral("RPT-%1-%2")
        .arg(now.toString(QStringLiteral("yyyyMMdd-hhmmss")))
        .arg(now.toMSecsSinceEpoch() % 1000, 3, 10, QLatin1Char('0'));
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
                                    rangeText(record.minimum(),
                                              record.maximum()).toHtmlEscaped(),
                                    resultClass,
                                    result);
        }
    }

    QVariantMap data;
    data[QStringLiteral("companyName")] =
        Settings::instance()->value(QStringLiteral("company/name"),
                                    QStringLiteral("某某科技有限公司"))
            .toString();
    data[QStringLiteral("reportId")] = generateReportId();
    data[QStringLiteral("taskNo")] = row.taskNo.isEmpty()
        ? dash() : row.taskNo;
    data[QStringLiteral("modelName")] = row.relayModel.isEmpty()
        ? dash() : row.relayModel;
    data[QStringLiteral("dutSn")] = row.relaySn.isEmpty()
        ? dash() : row.relaySn;
    data[QStringLiteral("slot")] = row.slot >= 0
        ? QStringLiteral("工位#%1").arg(row.slot + 1) : dash();
    data[QStringLiteral("operator")] = row.operatorName.isEmpty()
        ? dash() : row.operatorName;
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
            ? QStringLiteral("pass") : QStringLiteral("fail");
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
