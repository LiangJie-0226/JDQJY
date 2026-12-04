/**
 * @file ReportService.cpp
 * @brief ReportService 实现：基于 sub_task / measure_record 生成报告。
 */
#include "ReportService.h"
#include "service/ArchiveService.h"
#include "persist/Database.h"
#include <QUuid>
#include <memory>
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
#include <QTemporaryFile>
#include <QSaveFile>
#include <QFile>
#include <QRegularExpression>
#include <QPainter>
#include <QAbstractTextDocumentLayout>
#include <QtMath>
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

QString ReportService::generateHtml(const QString &subTaskId, const QString &archivePath,
                                     Database *mainSource, const QString &companyName)
{
    if (subTaskId.isEmpty())
        return {};

    std::unique_ptr<Database> archive;
    QString resolved = archivePath;
    if (resolved.isEmpty() && !ArchiveService::resolve(subTaskId, &resolved, nullptr, mainSource))
        return {};
    if (!resolved.isEmpty()) {
        QString error;
        if (!ArchiveService::verifyForRead(resolved, nullptr, &error)) return {};
        archive = std::make_unique<Database>(QUuid::createUuid().toString());
        if (!archive->openReadOnly(resolved)) return {};
    }
    Database *source = archive ? archive.get() : mainSource;
    SubTaskHistoryRow row;
    if (!SubTaskRepo::findHistoryById(subTaskId, &row, source))
        return {};

    TaskMetricSnapshot snapshot;
    if (!TaskMetricService().load(subTaskId, &snapshot, nullptr, source)) return {};
    const auto &records = snapshot.records;
    const auto &rules = snapshot.profile.metrics;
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
            return bounds(*rule);
        if (const auto *rule = matchingStandard(snapshot.defaultStandards, bit, channel, unit, -1))
            return bounds(*rule);
        return dash();
    };

    QString ruleRows;
    if (rules.isEmpty()) {
        ruleRows = QStringLiteral(
            "<tr><td colspan=\"5\">旧任务未保存判定规则快照</td></tr>");
    } else {
        for (const RelayMetricRule &rule : rules) {
            ruleRows += QStringLiteral(
                "<tr><td>%1</td><td>%2</td><td>%3</td><td>%4</td><td>%5</td></tr>")
                            .arg(rule.name.toHtmlEscaped(),
                                 rule.channel.isEmpty() ? dash() : rule.channel.toHtmlEscaped(),
                                 rule.unit.isEmpty() ? dash() : rule.unit.toHtmlEscaped(),
                                 displayRange(rule.itemBit, rule.channel, rule.unit, rule.linkId,
                                              rule.hasMin ? std::optional<double>{rule.minValue} : std::nullopt,
                                              rule.hasMax ? std::optional<double>{rule.maxValue} : std::nullopt).toHtmlEscaped(),
                                 rule.required ? QStringLiteral("必测")
                                               : QStringLiteral("选测"));
        }
    }

    QString measureRows;
    if (records.isEmpty()) {
        measureRows = QStringLiteral(
            "<tr><td colspan=\"6\">无测量数据</td></tr>");
    } else {
        int recordIndex=0;
        // 大表格会触发QTextDocument跨页反复布局；分段保留全部明细和重复表头。
        constexpr int rowsPerTable=100;
        const QString tableHeader=QStringLiteral("</table><table><thead><tr><th>指标</th><th>通道</th><th>轮次</th><th>实测值</th><th>标准范围</th><th>判定</th></tr></thead>");
        for (const MeasureRecord &record : records) {
            if(recordIndex>0 && recordIndex%rowsPerTable==0) measureRows+=tableHeader;
            ++recordIndex;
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
                "<tr data-measurement=%8><td>%1</td><td>%2</td><td>%3</td><td>%4</td><td>%5</td>"
                "<td class=\"%6\">%7</td></tr>")
                               .arg(record.itemName().toHtmlEscaped(),
                                    channel,
                                    QString::number(record.cycleNo()),
                                    value,
                                    displayRange(record.itemBit(), record.channel(), record.unit(), record.templateLinkId(),
                                                 record.minimum(), record.maximum()).toHtmlEscaped(),
                                    resultClass,
                                    result)
                               .arg(recordIndex);
        }
    }

    QVariantMap data;
    data[QStringLiteral("companyName")] =
        companyName.isNull() ? Settings::instance()->value(QStringLiteral("company/name"),
                                    QStringLiteral("某某科技有限公司"))
            .toString() : companyName;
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
                              const QString &outputPath, const QString &archivePath,
                              Database *mainSource, const QString &companyName)
{
    const QString html = generateHtml(subTaskId, archivePath, mainSource, companyName);
    if (html.isEmpty())
        return false;

    const QFileInfo info(outputPath);
    if(!QDir().mkpath(info.absolutePath())) return false;
    QTemporaryFile temporary(QDir(info.absolutePath()).filePath(QStringLiteral(".relay-report-XXXXXX.pdf")));
    if(!temporary.open()) return false;
    const QString temporaryPath=temporary.fileName(); temporary.close();
    QPrinter printer(QPrinter::PrinterResolution);
    printer.setResolution(96);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setOutputFileName(temporaryPath);
    printer.setPageSize(QPageSize(QPageSize::A4));
    printer.setPageMargins(QMarginsF(15,15,15,15),QPageLayout::Millimeter);
    QPainter painter;
    if(!painter.begin(&printer)) return false;
    const QRect printable=printer.pageLayout().paintRectPixels(printer.resolution());
    const qreal width=printable.width(),height=printable.height()-24;
    int pageNumber=0;
    const auto paint=[&](const QString &section) {
        // 一次只布局有限行；不让整份4万行文档反复计算跨页表格。
        QTextDocument document;
        document.setUndoRedoEnabled(false);
        document.documentLayout()->setPaintDevice(&printer);
        document.setHtml(section);
        document.setPageSize(QSizeF(width,height));
        const int pages=qMax(1,qCeil(document.documentLayout()->documentSize().height()/height));
        for(int index=0;index<pages;++index) {
            if(pageNumber>0 && !printer.newPage()) return false;
            ++pageNumber;
            painter.save();painter.translate(0,-index*height);
            QAbstractTextDocumentLayout::PaintContext context;
            context.clip=QRectF(0,index*height,width,height);
            painter.setClipRect(context.clip);
            document.documentLayout()->draw(&painter,context);
            painter.restore();
            painter.save();painter.setPen(Qt::darkGray);painter.setFont(QFont(QStringLiteral("Microsoft YaHei"),9));
            painter.drawText(QRectF(0,height+3,width,18),Qt::AlignRight,QStringLiteral("%1").arg(pageNumber));painter.restore();
        }
        return true;
    };
    const int measureHeading=html.indexOf(QStringLiteral("<h2>三、测量明细</h2>"));
    const int signatureHeading=html.indexOf(QStringLiteral("<h2>四、签章区</h2>"));
    const QRegularExpression measurement(QStringLiteral("<tr data-measurement=[^>]+>.*?</tr>"),QRegularExpression::DotMatchesEverythingOption);
    auto matches=measurement.globalMatch(html);QStringList rows;
    while(matches.hasNext()) rows.append(matches.next().captured());
    bool ok=true;
    if(rows.isEmpty() || measureHeading<0 || signatureHeading<0) ok=paint(html);
    else {
        const int measureStart=html.lastIndexOf(QStringLiteral("<div class=\"section\">"),measureHeading);
        const int signatureStart=html.lastIndexOf(QStringLiteral("<div class=\"section\">"),signatureHeading);
        const QString prefix=html.left(html.indexOf(QStringLiteral("<body>"))+6);
        ok=paint(html.left(measureStart)+QStringLiteral("</body></html>"));
        // 明细逐行绘制，保留换行和全部字符，避免重复富文本表格布局。
        const QStringList headings{QStringLiteral("指标"),QStringLiteral("通道"),QStringLiteral("轮次"),QStringLiteral("实测值"),QStringLiteral("标准范围"),QStringLiteral("判定")};
        const QList<qreal> weights{.20,.10,.08,.22,.25,.15};
        const QFont bodyFont(QStringLiteral("Microsoft YaHei"),10);
        const QFontMetricsF fontMetrics(bodyFont,&printer);
        qreal y=height;
        const auto footer=[&] { painter.save();painter.setFont(QFont(QStringLiteral("Microsoft YaHei"),9));painter.setPen(Qt::darkGray);painter.drawText(QRectF(0,height+3,width,18),Qt::AlignRight,QString::number(pageNumber));painter.restore(); };
        const auto drawCells=[&](const QStringList &cells,qreal top,qreal rowHeight,bool header,bool failed) {
            qreal x=0; painter.setFont(bodyFont);
            for(int column=0;column<6;++column) {
                const qreal cellWidth=width*weights[column];const QRectF rect(x,top,cellWidth,rowHeight);
                painter.setPen(QPen(QColor(QStringLiteral("#b8c7d8")),.5));painter.setBrush(header ? QColor(QStringLiteral("#eef3f9")) : Qt::white);painter.drawRect(rect);
                painter.setPen(column==5 && !header ? (failed ? QColor(QStringLiteral("#b42342")) : QColor(QStringLiteral("#172b45"))) : QColor(QStringLiteral("#172b45")));
                painter.drawText(rect.adjusted(4,3,-4,-3),Qt::AlignCenter|Qt::TextWordWrap,cells[column]);x+=cellWidth;
            }
        };
        const QRegularExpression cellPattern(QStringLiteral("<td[^>]*>(.*?)</td>"),QRegularExpression::DotMatchesEverythingOption);
        for(int rowIndex=0;ok && rowIndex<rows.size();++rowIndex) {
            QStringList cells;auto entries=cellPattern.globalMatch(rows[rowIndex]);
            while(entries.hasNext()) {
                QString text=entries.next().captured(1);text.replace("&lt;","<").replace("&gt;",">").replace("&quot;","\"").replace("&amp;","&");cells.append(text);
            }
            if(cells.size()!=6) {ok=false;break;}
            qreal rowHeight=fontMetrics.height()+8;
            for(int column=0;column<6;++column) rowHeight=qMax(rowHeight,fontMetrics.boundingRect(QRectF(0,0,width*weights[column]-8,1000),Qt::AlignCenter|Qt::TextWordWrap,cells[column]).height()+8);
            if(rowHeight>height-52) {ok=false;break;}
            if(y+rowHeight>height) {
                if(!printer.newPage()) {ok=false;break;}++pageNumber;footer();
                painter.setPen(QColor(QStringLiteral("#172b45")));painter.setFont(QFont(QStringLiteral("Microsoft YaHei"),12,QFont::Bold));
                painter.drawText(QRectF(0,0,width,24),Qt::AlignLeft,QStringLiteral("三、测量明细"));
                drawCells(headings,26,24,true,false);y=50;
            }
            drawCells(cells,y,rowHeight,false,cells[5]==QStringLiteral("FAIL"));y+=rowHeight;
        }
        if (ok) {
            const QString signatureHtml = prefix + html.mid(signatureStart);
            QTextDocument signature;
            signature.documentLayout()->setPaintDevice(&printer);
            signature.setHtml(signatureHtml);
            signature.setTextWidth(width);
            const qreal top = y + 20;
            if (top + signature.size().height() <= height) {
                painter.save();
                painter.translate(0, top);
                signature.drawContents(&painter);
                painter.restore();
            } else {
                ok = paint(signatureHtml);
            }
        }
    }
    painter.end();
    if(!ok) return false;
    if(printer.printerState()==QPrinter::Error || printer.printerState()==QPrinter::Aborted) return false;
    QFile generated(temporaryPath);
    if(!generated.open(QIODevice::ReadOnly) || generated.size()<10 || !generated.peek(5).startsWith("%PDF-")) return false;
    if(!generated.seek(qMax<qint64>(0,generated.size()-128)) || !generated.readAll().contains("%%EOF")) return false;
    generated.seek(0);
    QSaveFile destination(outputPath);
    if(!destination.open(QIODevice::WriteOnly)) return false;
    while(!generated.atEnd()) {
        const auto chunk=generated.read(1024*1024);
        if(chunk.isEmpty() && generated.error()!=QFile::NoError) return false;
        if(destination.write(chunk)!=chunk.size()) return false;
    }
    return destination.commit();
}
