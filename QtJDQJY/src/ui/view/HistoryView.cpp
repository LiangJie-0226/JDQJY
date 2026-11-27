/** @file HistoryView.cpp @brief 校验报告 QML 页面与查询、导出服务的连接。 */
#include "HistoryView.h"
#include "service/HistoryService.h"
#include "service/RelayTestProfileService.h"
#include "service/ReportService.h"
#include "ui/view/TaskMetricDialog.h"

#include <QDateTime>
#include <QDir>
#include <QStandardPaths>
#include <QQuickItem>

namespace {
const QString dateFormat = QStringLiteral("yyyy-MM-dd HH:mm");
constexpr int pageSize = 15;
}

HistoryView::HistoryView(HistoryService *historyService,
                         ReportService *reportService,
                         RelayTestProfileService *profileService,
                         TaskMetricService *metricService,
                         QQuickItem *page, QObject *parent)
    : QObject(parent)
    , m_historyService(historyService)
    , m_reportService(reportService)
    , m_profileService(profileService)
    , m_metricService(metricService)
{
    buildUi(page);
    reloadModelOptions();
    reload();
}

void HistoryView::buildUi(QQuickItem *root)
{
    m_view = root;
    if (auto *page = m_view) {
        connect(page, SIGNAL(searchRequested()), this, SLOT(onSearchClicked()));
        connect(page, SIGNAL(resetRequested()), this, SLOT(onResetClicked()));
        connect(page, SIGNAL(pageRequested(int)), this, SLOT(onPageChanged(int)));
        connect(page, SIGNAL(detailsRequested(QString)), this, SLOT(openDetail(QString)));
        connect(page, SIGNAL(exportRequested(QString,QUrl)), this, SLOT(exportReport(QString,QUrl)));
        connect(page, SIGNAL(deleteConfirmed(QString)), this, SLOT(deleteRecord(QString)));
        resetFilters();
    }
}

void HistoryView::reloadModelOptions()
{
    auto *page = m_view;
    if (!page)
        return;
    QVariantList models{QVariantMap{{"code", QString()}, {"label", tr("全部型号")}}};
    if (m_profileService) {
        for (const auto &option : m_profileService->catalog())
            models.append(QVariantMap{{"code", option.code},
                                      {"label", QStringLiteral("%1 · %2").arg(option.code, option.modelName)}});
    }
    page->setProperty("models", models);
}

void HistoryView::resetFilters()
{
    auto *page = m_view;
    if (!page)
        return;
    page->setProperty("reportFilter", QString());
    page->setProperty("batchFilter", QString());
    page->setProperty("modelFilter", QString());
    page->setProperty("resultFilter", QString());
    page->setProperty("fromFilter", QString());
    page->setProperty("toFilter", QString());
}

void HistoryView::reload()
{
    auto *page = m_view;
    if (!page || !m_historyService)
        return;

    HistoryQuery query;
    query.reportNo = page->property("reportFilter").toString().trimmed();
    query.modelKeyword = page->property("modelFilter").toString();
    query.dutLot = page->property("batchFilter").toString().trimmed();
    query.result = page->property("resultFilter").toString();
    const auto parseBound = [](const QString &text, bool endOfRange) {
        const auto date = QDate::fromString(text, Qt::ISODate);
        if (date.isValid())
            return QDateTime(date, endOfRange ? QTime(23, 59, 59, 999) : QTime(0, 0));
        const auto timestamp = QDateTime::fromString(text, dateFormat);
        return endOfRange && timestamp.isValid() ? timestamp.addMSecs(59999) : timestamp;
    };
    const QString from = page->property("fromFilter").toString().trimmed();
    const QString to = page->property("toFilter").toString().trimmed();
    query.from = parseBound(from, false);
    query.to = parseBound(to, true);
    if ((!from.isEmpty() && !query.from.isValid()) || (!to.isEmpty() && !query.to.isValid())
        || (query.from.isValid() && query.to.isValid() && query.from > query.to)) {
        page->setProperty("feedback", tr("请输入有效的起止日期，格式为 YYYY-MM-DD。"));
        return;
    }
    query.pageSize = pageSize;
    const int count = m_historyService->totalCount(query);
    const int pages = qMax(1, (count + pageSize - 1) / pageSize);
    query.page = m_page = qBound(1, m_page, pages);

    QVariantList items;
    for (const HistoryRecord &record : m_historyService->search(query)) {
        const QString model = record.modelCodeSnapshot.isEmpty()
            ? (record.modelCode.isEmpty() ? record.modelName : record.modelCode) : record.modelCodeSnapshot;
        const QString caseName = record.testCaseNameSnapshot.isEmpty()
            ? record.testCaseName : record.testCaseNameSnapshot;
        const QString version = record.testCaseVersionSnapshot.isEmpty()
            ? record.testCaseVersion : record.testCaseVersionSnapshot;
        items.append(QVariantMap{
            {"id", record.subTaskId}, {"reportNo", record.reportNo}, {"taskNo", record.taskNo}, {"result", record.result},
            {"suggestedFile", QUrl::fromLocalFile(QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
                .filePath((record.reportNo.isEmpty() ? QStringLiteral("relay-report") : record.reportNo) + QStringLiteral(".pdf")))},
            {"model", model}, {"caseName", version.isEmpty() ? caseName : tr("%1 v%2").arg(caseName, version)},
            {"serial", record.relaySn}, {"cycles", tr("%1/%2").arg(record.completedCycleCount).arg(record.plannedCycleCount)},
            {"started", record.startedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))},
            {"finished", record.finishedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))}
        });
    }
    page->setProperty("reports", items);
    page->setProperty("currentPage", m_page);
    page->setProperty("pageCount", pages);
    page->setProperty("totalCount", count);
    page->setProperty("feedback", QString());
}

void HistoryView::openDetail(const QString &subTaskId)
{
    if (subTaskId.isEmpty() || !m_metricService)
        return;
    if (TaskMetricDialog *existing = m_detailDialogs.value(subTaskId)) {
        existing->raise();
        existing->requestActivate();
        return;
    }
    auto *dialog = new TaskMetricDialog(m_metricService, subTaskId, false, m_view->window());
    m_detailDialogs.insert(subTaskId, dialog);
    connect(dialog, &QObject::destroyed, this, [this, subTaskId]() {
        m_detailDialogs.remove(subTaskId);
    });
    dialog->show();
}

void HistoryView::exportReport(const QString &subTaskId, const QUrl &url)
{
    auto *page = m_view;
    if (!page || !m_reportService || subTaskId.isEmpty() || !url.isLocalFile())
        return;
    const QString path = url.toLocalFile();
    const bool ok = m_reportService->exportPdf(subTaskId, path);
    page->setProperty("feedback", ok ? tr("报告已保存到 %1").arg(path) : tr("PDF 报告生成失败。"));
}

void HistoryView::deleteRecord(const QString &subTaskId)
{
    auto *page = m_view;
    if (!page || !m_historyService || subTaskId.isEmpty())
        return;
    QString error;
    if (!m_historyService->deleteRecord(subTaskId, &error)) {
        page->setProperty("feedback", error.isEmpty() ? tr("数据库删除失败。") : error);
        return;
    }
    if (TaskMetricDialog *detail = m_detailDialogs.value(subTaskId))
        detail->close();
    reload();
}

void HistoryView::onSearchClicked()
{
    m_page = 1;
    reload();
}

void HistoryView::onResetClicked()
{
    resetFilters();
    onSearchClicked();
}

void HistoryView::onPageChanged(int page)
{
    m_page = page;
    reload();
}
