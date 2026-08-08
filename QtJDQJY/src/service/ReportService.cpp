/**
 * @file ReportService.cpp
 * @brief ReportService 实现：纯字符串模板替换 + QPrinter PDF 导出。
 *
 * 技术要点：
 * 1. HTML 模板以内置静态字符串形式存在，通过 {{key}} 占位符注入数据。
 * 2. 数据层自动调用 SessionRepo::getById() 与 ResultRepo::queryBySession() 获取。
 * 3. 阈值判定采用硬编码标准（与 StandardCompareWidget 一致），后续可接入 relay_template。
 * 4. PDF 输出使用 QTextDocument + QPrinter，无需外部依赖。
 */
#include "ReportService.h"
#include "model/TestSession.h"
#include "model/Measurement.h"
#include "persist/Repository/SessionRepo.h"
#include "persist/Repository/ResultRepo.h"
#include "util/Settings.h"

#include <QDateTime>
#include <QFileInfo>
#include <QDir>
#include <QTextDocument>
#include <QPrinter>
#include <QPageSize>
#include <QPageLayout>
#include <QMarginsF>
#include <QDebug>

// ------------------------------------------------------------------
// 内置 HTML 模板
// ------------------------------------------------------------------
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
      <tr><td>被测型号</td><td>{{modelName}}</td><td>DUT SN</td><td>{{dutSn}}</td></tr>
      <tr><td>批次号</td><td>{{dutLot}}</td><td>测试时间</td><td>{{testTime}}</td></tr>
      <tr><td>环境温度</td><td>{{temp}}°C</td><td>湿度</td><td>{{humidity}}%RH</td></tr>
      <tr><td>测试结论</td><td colspan="3" class="{{resultClass}}">{{overallResult}}</td></tr>
    </table>
  </div>

  <div class="section">
    <h2>二、线圈参数</h2>
    <table>
      <tr><th>参数</th><th>实测值</th><th>标准范围</th><th>判定</th></tr>
      <tr><td>线圈电阻</td><td>{{coilR}}</td><td>{{coilRStd}}</td><td class="{{coilRClass}}">{{coilRVerdict}}</td></tr>
      <tr><td>吸合电压</td><td>{{pickupV}}</td><td>{{pickupVStd}}</td><td class="{{pickupVClass}}">{{pickupVVerdict}}</td></tr>
      <tr><td>释放电压</td><td>{{releaseV}}</td><td>{{releaseVStd}}</td><td class="{{releaseVClass}}">{{releaseVVerdict}}</td></tr>
    </table>
  </div>

  <div class="section">
    <h2>三、触点参数（每对）</h2>
    <table>
      <tr><th>触点</th><th>触点电压</th><th>触点电阻</th><th>动作时间</th><th>判定</th></tr>
      {{contactTableRows}}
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

// ------------------------------------------------------------------
// 构造
// ------------------------------------------------------------------
ReportService::ReportService(QObject *parent) : QObject(parent) {}

// ------------------------------------------------------------------
// 生成报告编号
// ------------------------------------------------------------------
QString ReportService::generateReportId()
{
    QDateTime now = QDateTime::currentDateTime();
    return QStringLiteral("RPT-%1-%2")
        .arg(now.toString(QStringLiteral("yyyyMMdd-hhmmss")))
        .arg(now.toMSecsSinceEpoch() % 1000, 3, 10, QChar('0'));
}

// ------------------------------------------------------------------
// 加载内置模板
// ------------------------------------------------------------------
QString ReportService::loadTemplate()
{
    return QString::fromUtf8(s_htmlTemplate);
}

// ------------------------------------------------------------------
// 简单模板替换 {{key}}
// ------------------------------------------------------------------
QString ReportService::renderTemplate(const QString &tmpl, const QVariantMap &data)
{
    QString html = tmpl;
    for (auto it = data.begin(); it != data.end(); ++it) {
        html.replace(QStringLiteral("{{%1}}").arg(it.key()), it.value().toString());
    }
    return html;
}

// ------------------------------------------------------------------
// 生成 HTML
// ------------------------------------------------------------------
/**
 * @brief 取数（会话 + 测量记录）、按阈值判定、组装模板数据并渲染完整 HTML。
 *        阈值与 StandardCompareWidget 保持一致，缺失数据显示 "--"。
 */
QString ReportService::generateHtml(int sessionId)
{
    TestSession *session = SessionRepo::getById(sessionId, nullptr);
    if (!session) {
        qWarning() << "ReportService: session not found, id =" << sessionId;
        return QString();
    }

    QList<Measurement *> results = ResultRepo::queryBySession(sessionId, nullptr);

    // ---- 提取线圈参数 ----
    double coilR = -1.0;
    double pickupV = -1.0;
    double releaseV = -1.0;
    bool hasCoilR = false;
    bool hasPickupV = false;
    bool hasReleaseV = false;

    // ---- 按通道分组触点数据 ----
    struct ContactData {
        double contactR = -1.0;
        QString contactRUnit;
        double actionTime = -1.0;
        QString actionTimeUnit;
        bool hasContactR() const { return contactR >= 0; }
        bool hasActionTime() const { return actionTime >= 0; }
    };
    QMap<int, ContactData> contacts;

    for (Measurement *m : results) {
        if (!m)
            continue;

        int type = m->itemType();
        double val = m->value();
        const QString &unit = m->unit();

        switch (type) {
        case 2: // 线圈电阻
            coilR = val;
            hasCoilR = true;
            break;
        case 4: // 吸合电压
            pickupV = val;
            hasPickupV = true;
            break;
        case 6: // 释放电压
            releaseV = val;
            hasReleaseV = true;
            break;
        case 3: // 触点电阻
            contacts[m->channel()].contactR = val;
            contacts[m->channel()].contactRUnit = unit;
            break;
        case 5: // 吸合时间（动作时间）
            contacts[m->channel()].actionTime = val;
            contacts[m->channel()].actionTimeUnit = unit;
            break;
        default:
            break;
        }
    }

    // ---- 阈值判定辅助 Lambda（与 StandardCompareWidget 一致） ----
    auto verdictCoilR = [](double v) { return (v >= 70.0 && v <= 100.0); };
    auto verdictPickupV = [](double v) { return v <= 3.75; };
    auto verdictReleaseV = [](double v) { return v >= 0.50; };
    auto verdictContactR = [](double v, const QString &unit) {
        if (unit == QLatin1String("Ω") || unit == QLatin1String("ohm") || unit == QLatin1String("Ohm"))
            return v <= 0.1;
        // 默认按 mΩ 处理
        return v <= 100.0;
    };
    auto verdictActionTime = [](double v, const QString &unit) {
        if (unit == QLatin1String("s") || unit == QLatin1String("S") || unit == QLatin1String("sec"))
            return v <= 0.01;
        // 默认按 ms 处理
        return v <= 10.0;
    };

    // ---- 构建触点参数表格行 ----
    QString contactRows;
    if (contacts.isEmpty()) {
        contactRows = QStringLiteral("<tr><td colspan=\"5\">无触点测量数据</td></tr>");
    } else {
        for (auto it = contacts.begin(); it != contacts.end(); ++it) {
            int ch = it.key();
            const ContactData &cd = it.value();

            QString rStr = cd.hasContactR()
                               ? QStringLiteral("%1 %2").arg(QString::number(cd.contactR, 'f', 2), cd.contactRUnit)
                               : QStringLiteral("--");
            QString tStr = cd.hasActionTime()
                               ? QStringLiteral("%1 %2").arg(QString::number(cd.actionTime, 'f', 2), cd.actionTimeUnit)
                               : QStringLiteral("--");

            bool pass = true;
            bool hasData = false;
            if (cd.hasContactR()) {
                hasData = true;
                if (!verdictContactR(cd.contactR, cd.contactRUnit))
                    pass = false;
            }
            if (cd.hasActionTime()) {
                hasData = true;
                if (!verdictActionTime(cd.actionTime, cd.actionTimeUnit))
                    pass = false;
            }

            QString verdict = hasData ? (pass ? QStringLiteral("PASS") : QStringLiteral("FAIL")) : QStringLiteral("--");
            QString cls = hasData ? (pass ? QStringLiteral("pass") : QStringLiteral("fail")) : QStringLiteral("");

            contactRows += QStringLiteral(
                               "<tr><td>PAIR-%1</td><td>--</td><td>%2</td><td>%3</td><td class=\"%4\">%5</td></tr>\n")
                               .arg(ch)
                               .arg(rStr, tStr, cls, verdict);
        }
    }

    // ---- 组装模板数据 ----
    QVariantMap data;
    data[QStringLiteral("companyName")] = Settings::instance()->value(QStringLiteral("company/name"), QStringLiteral("某某科技有限公司")).toString();
    data[QStringLiteral("reportId")] = generateReportId();
    data[QStringLiteral("modelName")] = Settings::instance()->value(QStringLiteral("relay/modelName"), QStringLiteral("--")).toString();
    data[QStringLiteral("dutSn")] = session->dutSn().isEmpty() ? QStringLiteral("--") : session->dutSn();
    data[QStringLiteral("dutLot")] = session->dutLot().isEmpty() ? QStringLiteral("--") : session->dutLot();
    data[QStringLiteral("testTime")] = session->finishedAt().isValid()
                                           ? session->finishedAt().toString(QStringLiteral("yyyy-MM-dd hh:mm:ss"))
                                           : session->startedAt().toString(QStringLiteral("yyyy-MM-dd hh:mm:ss"));
    data[QStringLiteral("temp")] = QString::number(session->ambientTemp(), 'f', 1);
    data[QStringLiteral("humidity")] = QString::number(session->ambientHumidity(), 'f', 1);

    QString overall = session->overallResult().isEmpty() ? QStringLiteral("PENDING") : session->overallResult();
    data[QStringLiteral("overallResult")] = overall;
    data[QStringLiteral("resultClass")] = (overall == QLatin1String("PASS")) ? QStringLiteral("pass") : QStringLiteral("fail");

    // 线圈电阻
    if (hasCoilR) {
        data[QStringLiteral("coilR")] = QStringLiteral("%1 Ω").arg(QString::number(coilR, 'f', 2));
        bool ok = verdictCoilR(coilR);
        data[QStringLiteral("coilRVerdict")] = ok ? QStringLiteral("PASS") : QStringLiteral("FAIL");
        data[QStringLiteral("coilRClass")] = ok ? QStringLiteral("pass") : QStringLiteral("fail");
    } else {
        data[QStringLiteral("coilR")] = QStringLiteral("--");
        data[QStringLiteral("coilRVerdict")] = QStringLiteral("--");
        data[QStringLiteral("coilRClass")] = QStringLiteral("");
    }
    data[QStringLiteral("coilRStd")] = QStringLiteral("70~100Ω");

    // 吸合电压
    if (hasPickupV) {
        data[QStringLiteral("pickupV")] = QStringLiteral("%1 V").arg(QString::number(pickupV, 'f', 2));
        bool ok = verdictPickupV(pickupV);
        data[QStringLiteral("pickupVVerdict")] = ok ? QStringLiteral("PASS") : QStringLiteral("FAIL");
        data[QStringLiteral("pickupVClass")] = ok ? QStringLiteral("pass") : QStringLiteral("fail");
    } else {
        data[QStringLiteral("pickupV")] = QStringLiteral("--");
        data[QStringLiteral("pickupVVerdict")] = QStringLiteral("--");
        data[QStringLiteral("pickupVClass")] = QStringLiteral("");
    }
    data[QStringLiteral("pickupVStd")] = QStringLiteral("≤3.75V");

    // 释放电压
    if (hasReleaseV) {
        data[QStringLiteral("releaseV")] = QStringLiteral("%1 V").arg(QString::number(releaseV, 'f', 2));
        bool ok = verdictReleaseV(releaseV);
        data[QStringLiteral("releaseVVerdict")] = ok ? QStringLiteral("PASS") : QStringLiteral("FAIL");
        data[QStringLiteral("releaseVClass")] = ok ? QStringLiteral("pass") : QStringLiteral("fail");
    } else {
        data[QStringLiteral("releaseV")] = QStringLiteral("--");
        data[QStringLiteral("releaseVVerdict")] = QStringLiteral("--");
        data[QStringLiteral("releaseVClass")] = QStringLiteral("");
    }
    data[QStringLiteral("releaseVStd")] = QStringLiteral("≥0.50V");

    data[QStringLiteral("contactTableRows")] = contactRows;

    // ---- 清理临时对象 ----
    delete session;
    qDeleteAll(results);

    return renderTemplate(loadTemplate(), data);
}

// ------------------------------------------------------------------
// 导出 PDF
// ------------------------------------------------------------------
/**
 * @brief 生成 HTML 后经 QTextDocument + QPrinter 输出 A4 PDF，自动创建目标目录。
 */
bool ReportService::exportPdf(int sessionId, const QString &outputPath)
{
    QString html = generateHtml(sessionId);
    if (html.isEmpty())
        return false;

    QFileInfo fi(outputPath);
    QDir().mkpath(fi.absolutePath());

    QTextDocument doc;
    doc.setHtml(html);

    QPrinter printer(QPrinter::PrinterResolution);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setOutputFileName(outputPath);
    printer.setPageSize(QPageSize(QPageSize::A4));
    printer.setPageMargins(QMarginsF(15, 15, 15, 15), QPageLayout::Millimeter);

    doc.print(&printer);
    return QFileInfo::exists(outputPath);
}
