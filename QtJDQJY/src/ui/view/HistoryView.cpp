/** @file HistoryView.cpp @brief 校验报告 QML 页面与查询、导出服务的连接。 */
#include "HistoryView.h"
#include "service/ArchiveService.h"
#include "persist/Database.h"
#include "persist/Repository/SubTaskRepo.h"
#include <QThread>
#include <memory>
#include <QUuid>
#include <QTimer>
#include <QFileInfo>
#include "util/Settings.h"
#include "util/SettingsValidation.h"
#include "service/HistoryService.h"
#include "service/RelayTestProfileService.h"
#include "service/ReportService.h"
#include "service/TaskRecoveryStore.h"
#include "ui/view/TaskMetricDialog.h"

#include <QDateTime>
#include <QDir>
#include <QStandardPaths>
#include <QQuickItem>
#include <QMap>

namespace {
const auto historyQueryName = QStringLiteral("historyQueryWorker");

struct HistoryPage {
    QVariantList reports;
    QVariantList batches;
    int page = 1;
    int pages = 1;
    int count = 0;
    bool ok = false;
};

void readHistoryPage(HistoryQuery query, HistoryPage &result)
{
    const auto tr = [](const char *text) { return HistoryView::tr(text); };
    HistoryService service;
    const int count = service.totalCount(query, true);
    const int pages = qMax(1, (count + query.pageSize - 1) / query.pageSize);
    query.page = qBound(1, query.page, pages);
    QVariantList items;
    QMap<QString,QVariantMap> batches; QStringList batchOrder;
    for (const HistoryRecord &record : service.search(query, true)) {
        const QString model = record.modelCodeSnapshot.isEmpty()
            ? (record.modelCode.isEmpty() ? record.modelName : record.modelCode) : record.modelCodeSnapshot;
        const QString caseName = record.testCaseNameSnapshot.isEmpty()
            ? record.testCaseName : record.testCaseNameSnapshot;
        const QString version = record.testCaseVersionSnapshot.isEmpty()
            ? record.testCaseVersion : record.testCaseVersionSnapshot;
        RelayTestProfile profile;
        const bool frozen = TaskRecoveryStore::loadProfile(record.subTaskId, &profile);
        const bool aging = frozen ? profile.caseRule.mode == RelayCaseRule::Mode::Aging
                                  : caseName.contains(tr("老化"));
        const bool stepUp = frozen ? profile.caseRule.mode == RelayCaseRule::Mode::StepUp
                                   : caseName.contains(tr("步进"));
        const QString testType = aging ? tr("老化测试") : stepUp ? tr("步进升压测试")
            : frozen ? tr("额定电压综合测试") : caseName;
        items.append(QVariantMap{
            {"calibStatus",record.calibStatus},{"batchId",record.calibTaskId},{"slot",record.slot+1},{"id", record.subTaskId}, {"reportNo", record.reportNo}, {"taskNo", record.taskNo}, {"result", record.result},
            {"suggestedFile", QUrl::fromLocalFile(QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
                .filePath((record.reportNo.isEmpty() ? QStringLiteral("relay-report") : record.reportNo) + QStringLiteral(".pdf")))},
            {"model", model}, {"caseName", version.isEmpty() ? caseName : tr("%1 v%2").arg(caseName, version)},
            {"testType", testType}, {"aging", aging},
            {"completedRounds", record.completedCycleCount}, {"plannedRounds", record.plannedCycleCount},
            {"serial", record.relaySn}, {"cycles", tr("%1 / %2").arg(record.completedCycleCount).arg(record.plannedCycleCount)},
            {"archived", record.archived},
            {"started", record.startedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))},
            {"finished", record.finishedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))}
        });
    }
    // 筛选命中任一子报告后，主任务仍展示全部工位及全批汇总。
    for(const auto &entry:items) {
        const auto child=entry.toMap(); const auto id=child.value("batchId").toString();
        if(!batches.contains(id)) {
            batchOrder.append(id);
            batches[id]={{"id",id},{"calibStatus",child.value("calibStatus")},{"taskNo",child.value("taskNo")},{"representativeId",child.value("id")},
                {"archived",child.value("archived")},{"children",QVariantList{}},{"models",QStringList{}},
                {"aging",false},{"canResume",false},{"testTypes",QStringList{}},
                {"cases",QStringList{}},{"pass",0},{"fail",0},{"aborted",0},{"pending",0}};
        }
        auto &batch=batches[id]; auto children=batch.value("children").toList(); children.append(child); batch["children"]=children;
        for(const auto &pair:{qMakePair(QString("models"),QString("model")),qMakePair(QString("cases"),QString("caseName"))}) {
            auto list=batch.value(pair.first).toStringList(); const auto text=child.value(pair.second).toString();
            if(!list.contains(text)) list.append(text);
            batch[pair.first]=list;
        }
        auto testTypes = batch.value("testTypes").toStringList();
        const auto testType = child.value("testType").toString();
        if (!testType.isEmpty() && !testTypes.contains(testType))
            testTypes.append(testType);
        batch["testTypes"] = testTypes;
        const auto result=child.value("result").toString();
        if (child.value("aging").toBool()) {
            batch["aging"] = true;
            if (result != "PENDING" && child.value("completedRounds").toInt() < child.value("plannedRounds").toInt())
                batch["canResume"] = true;
        }
        const auto key=result=="PASS" ? "pass" : result=="FAIL" ? "fail" : result=="ABORTED" ? "aborted" : "pending";
        batch[key]=batch.value(key).toInt()+1;
        const auto started=child.value("started").toString(),finished=child.value("finished").toString();
        if(!started.isEmpty() && (batch.value("started").toString().isEmpty() || started<batch.value("started").toString())) batch["started"]=started;
        if(finished>batch.value("finished").toString()) batch["finished"]=finished;
    }
    QVariantList grouped;
    for(const auto &id:batchOrder) {
        auto batch=batches[id]; const auto children=batch.value("children").toList();
        batch["stationCount"]=children.size(); batch["completed"]=children.size()-batch.value("pending").toInt();
        batch["model"]=batch.value("models").toStringList().size()>1 ? tr("多型号") : batch.value("models").toStringList().join(" / ");
        batch["testType"] = batch.value("testTypes").toStringList().join(" / ");
        batch["caseName"]=batch.value("cases").toStringList().join(" / ");
        batch["state"]=batch.value("pending").toInt()>0 ? (batch.value("calibStatus").toString()=="RUNNING" ? tr("执行中") : tr("待结束")) : batch.value("fail").toInt()>0 ? tr("含不通过")
            : batch.value("aborted").toInt()>0 ? tr("含中止") : tr("全部通过");
        grouped.append(batch);
    }
    result.reports = std::move(items);
    result.batches = std::move(grouped);
    result.page = query.page;
    result.pages = pages;
    result.count = count;
}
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
    m_archiveTimer = new QTimer(this);
    m_archiveTimer->setInterval(60000);
    connect(m_archiveTimer, &QTimer::timeout, this, &HistoryView::scheduleArchive);
    m_archiveTimer->start();
    QTimer::singleShot(0,this,&HistoryView::scheduleArchive);
}

void HistoryView::buildUi(QQuickItem *root)
{
    m_view = root;
    if (auto *page = m_view.data()) {
        connect(page, SIGNAL(searchRequested()), this, SLOT(onSearchClicked()));
        connect(page, SIGNAL(resetRequested()), this, SLOT(onResetClicked()));
        connect(page, SIGNAL(pageRequested(int)), this, SLOT(onPageChanged(int)));
        connect(page, SIGNAL(detailsRequested(QString)), this, SLOT(openDetail(QString)));
        connect(page, SIGNAL(exportRequested(QString,QUrl)), this, SLOT(exportReport(QString,QUrl)));
        connect(page, SIGNAL(deleteConfirmed(QString)), this, SLOT(deleteBatch(QString)));
        connect(page, SIGNAL(batchArchiveRequested(QString)), this, SLOT(previewArchiveBatch(QString)));
        connect(page, SIGNAL(batchArchiveOpenRequested(QString)), this, SLOT(openBatchArchive(QString)));
        connect(page, SIGNAL(batchArchiveConfirmed(QString)), this, SLOT(archiveBatch(QString)));
        connect(page, SIGNAL(archiveCreateRequested(QString,QUrl)), this, SLOT(createArchive(QString,QUrl)));
        connect(page, SIGNAL(archiveRelocateRequested(QString,QUrl)), this, SLOT(relocateArchive(QString,QUrl)));
        connect(page, SIGNAL(archiveRelinkRequested(QString,QUrl)), this, SLOT(relinkArchive(QString,QUrl)));
        connect(page, SIGNAL(archiveOpenRequested(QUrl)), this, SLOT(openArchive(QUrl)));
        connect(page, SIGNAL(archiveDetailsRequested(QString,QString)), this, SLOT(archiveDetail(QString,QString)));
        connect(page, SIGNAL(archiveExportRequested(QString,QString,QUrl)), this, SLOT(archiveExport(QString,QString,QUrl)));
        connect(page, SIGNAL(archiveBackupRequested(QString,QUrl)), this, SLOT(backupArchive(QString,QUrl)));
        resetFilters();
    }
}

void HistoryView::reloadModelOptions()
{
    auto *page = m_view.data();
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
    auto *page = m_view.data();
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
    auto *page = m_view.data();
    if (!page || !m_historyService)
        return;

    // 查询期间只保留最新请求，避免连续翻页或搜索堆积。
    if (auto *worker = findChild<QThread *>(historyQueryName, Qt::FindDirectChildrenOnly)) {
        worker->setProperty("reloadPending", true);
        return;
    }

    HistoryQuery query;
    query.reportNo = page->property("reportFilter").toString().trimmed();
    query.pageSize = qBound(10, Settings::instance()->value("system_config/historyPageSize",20).toInt(),200);
    query.page = m_page;
    const QString path = Database::instance()->filePath();
    auto result = std::make_shared<HistoryPage>();
    auto *worker = QThread::create([path, query, result] {
        result->ok = Database::withReadOnlyConnection(path, [&] {
            readHistoryPage(query, *result);
        });
    });
    worker->setParent(this);
    worker->setObjectName(historyQueryName);
    connect(worker, &QThread::finished, this, [this, worker, result, pageSize = query.pageSize] {
        const bool pending = worker->property("reloadPending").toBool();
        worker->setObjectName(QString());
        worker->deleteLater();
        if (pending) {
            reload();
            return;
        }
        auto *page = m_view.data();
        if (!page)
            return;
        if (!result->ok) {
            page->setProperty("feedback", tr("无法读取试验记录。"));
            return;
        }
        m_page = result->page;
        page->setProperty("batchMode", true);
        page->setProperty("batches", result->batches);
        page->setProperty("reports", result->reports);
        page->setProperty("currentPage", m_page);
        page->setProperty("pageSize", pageSize);
        page->setProperty("pageCount", result->pages);
        page->setProperty("totalCount", result->count);
        if (!m_archiveThread)
            page->setProperty("feedback", QString());
        QTimer::singleShot(0, this, &HistoryView::scheduleArchive);
    });
    worker->start();
}

void HistoryView::openDetail(const QString &subTaskId)
{
    if (!m_view || subTaskId.isEmpty() || !m_metricService)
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
    startReportExport(subTaskId, url, {});
}

bool HistoryView::startReadTask(const QString &message, std::function<void()> work,
                                 std::function<void()> completed)
{
    if (!m_view || m_archiveThread) return false;
    m_view->setProperty("archiveBusy", true);
    m_view->setProperty("feedback", message);
    auto *worker = QThread::create(std::move(work));
    worker->setParent(this);
    m_archiveThread = worker;
    connect(worker, &QThread::finished, this, [this, completed = std::move(completed)] {
        m_archiveThread = nullptr;
        if (m_view) {
            m_view->setProperty("archiveBusy", false);
            completed();
        }
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
    return true;
}

void HistoryView::startReportExport(const QString &subTaskId, const QUrl &url,
                                    const QString &archivePath)
{
    if (!m_view || !m_reportService || subTaskId.isEmpty() || !url.isLocalFile()) return;
    const QString output = url.toLocalFile();
    const QString databasePath = Database::instance()->filePath();
    // Settings and UI objects stay on the GUI thread; pass immutable values to the worker.
    const QString company = Settings::instance()->value("company/name",
        QStringLiteral("某某科技有限公司")).toString();
    struct Result { bool ok = false; QString error; };
    auto result = std::make_shared<Result>();
    startReadTask(tr("正在生成 PDF 报告…"), [databasePath, output, subTaskId, archivePath, company, result] {
        Database database(QUuid::createUuid().toString());
        if (!database.openReadOnly(databasePath)) { result->error = database.lastError(); return; }
        ReportService service;
        result->ok = service.exportPdf(subTaskId, output, archivePath, &database,
            company.isNull() ? QStringLiteral("") : company);
        if (!result->ok) result->error = QStringLiteral("报告读取或 PDF 生成失败");
    }, [this, result, output] {
        m_view->setProperty("feedback", result->ok ? tr("报告已保存到 %1").arg(output)
            : tr("PDF 报告生成失败：%1").arg(result->error));
    });
}

void HistoryView::deleteBatch(const QString &batchId)
{
    auto *page = m_view.data();
    if (!page || !m_historyService || batchId.isEmpty() || m_archiveThread)
        return;
    QString error;
    QStringList deletedReports;
    if (!m_historyService->deleteBatch(batchId, &error, &deletedReports)) {
        page->setProperty("feedback", error.isEmpty() ? tr("数据库删除失败。") : error);
        return;
    }
    for (const auto &subTaskId : deletedReports) {
        if (TaskMetricDialog *detail = m_detailDialogs.value(subTaskId))
            detail->close();
    }
    reload();
}

HistoryView::~HistoryView()
{
    if (auto *worker = findChild<QThread *>(historyQueryName, Qt::FindDirectChildrenOnly))
        worker->wait();
    if (m_archiveThread)
        m_archiveThread->wait();
}

void HistoryView::createArchive(const QString &subTaskId, const QUrl &url)
{
    startArchive(subTaskId, url, false);
}

void HistoryView::relocateArchive(const QString &subTaskId, const QUrl &url)
{
    startArchive(subTaskId, url, true);
}

void HistoryView::relinkArchive(const QString &subTaskId, const QUrl &url)
{
    if (!m_view || !url.isLocalFile()) return;
    SubTaskHistoryRow row;
    if (!SubTaskRepo::findHistoryById(subTaskId, &row)) return;
    const QString databasePath = Database::instance()->filePath();
    const QString path = url.toLocalFile();
    const QString batch = row.calibTaskId;
    struct Result { bool ok = false; QString error; };
    auto result = std::make_shared<Result>();
    startReadTask(tr("正在校验归档并更新位置…"), [databasePath, path, batch, result] {
        Database database(QUuid::createUuid().toString());
        if (!database.open(databasePath)) { result->error = database.lastError(); return; }
        result->ok = ArchiveService::relink(batch, path, &result->error, &database);
    }, [this, result] {
        m_view->setProperty("feedback", result->ok ? tr("归档位置已更新") : result->error);
    });
}

void HistoryView::startArchive(const QString &subTaskId, const QUrl &url, bool relocate,
                               const QString &backupPath)
{
    if (!m_view || !url.isLocalFile() || m_archiveThread)
        return;
    SubTaskHistoryRow row;
    if (!SubTaskRepo::findHistoryById(subTaskId, &row))
        return;
    const QString source = Database::instance()->filePath();
    const QString destination = url.toLocalFile();
    const QString batch = row.calibTaskId;
    m_view->setProperty("archiveBusy", true);
    m_view->setProperty("feedback", tr("正在生成完整批次归档副本…"));
    auto *worker = QThread::create([this, source, batch, destination, relocate, backupPath] {
        QString error;
        bool ok = ArchiveService::create(source, batch, destination, &error);
        if (ok && !backupPath.isEmpty())
            ok = ArchiveService::backup(destination, backupPath, &error);
        if (ok && relocate)
            ok = ArchiveService::relocate(source, batch, destination, &error);
        QMetaObject::invokeMethod(this, [this, ok, error, destination, relocate] {
            if (m_view) {
                if (ok && relocate) reload();
                if(relocate) m_view->setProperty("archiveStatus",ok ? tr("自动归档：已完成，报告仍可查看，原明细已转入归档库") : tr("自动归档失败：%1；主库明细保留，请检查路径或磁盘").arg(error));
                m_view->setProperty("feedback", ok
                    ? (relocate ? tr("归档已接管批次明细：%1").arg(destination)
                                : tr("归档副本已校验：%1；主库数据保留。").arg(destination))
                    : tr("归档失败：%1").arg(error));
            }
        }, Qt::QueuedConnection);
    });
    worker->setParent(this);
    m_archiveThread = worker;
    connect(worker, &QThread::finished, this, [this] {
        m_archiveThread = nullptr;
        if (m_view) m_view->setProperty("archiveBusy", false);
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}

void HistoryView::scheduleArchive()
{
    auto *settings = Settings::instance();
    if(!m_view) return;
    if(m_archiveThread) { m_view->setProperty("archiveStatus",tr("自动归档：后台处理中")); return; }
    if(!settings->value("archive/enabled",true).toBool()) { m_view->setProperty("archiveStatus",tr("自动归档：已在系统设置中关闭")); return; }
    const int retainDays=settings->value("archive/retainDays",30).toInt();
    const QString directory=settings->value("archive/directory").toString();
    const QString backupDirectory=settings->value("archive/backupDirectory").toString();
    QVariantMap checked; QString policyError;
    if(!SettingsValidation::normalize({{"archive/enabled",true},{"archive/directory",directory},{"archive/backupDirectory",backupDirectory}}, {}, &checked,&policyError)) {
        m_view->setProperty("archiveStatus",tr("自动归档暂停：%1").arg(policyError)); return;
    }
    QString error;
    const QString batch = ArchiveService::nextCandidate(
        settings->value("archive/retainDays", 30).toInt(), &error);
    if (batch.isEmpty()) {
        m_view->setProperty("archiveStatus",error.isEmpty()
            ? tr("自动归档：空闲时检查，已结束批次保留%1天；当前无可处理批次或有试验未结束").arg(retainDays)
            : tr("自动归档检查失败：%1").arg(error));
        return;
    }
    archiveBatch(batch);
}

bool HistoryView::archiveLocations(QString *directory, QString *backupDirectory, QString *error) const
{
    auto *settings = Settings::instance();
    *directory = settings->value("archive/directory").toString();
    *backupDirectory = settings->value("archive/backupDirectory").toString();
    QVariantMap checked;
    return SettingsValidation::normalize({{"archive/enabled", true}, {"archive/directory", *directory},
                                          {"archive/backupDirectory", *backupDirectory}}, {}, &checked, error);
}

void HistoryView::previewArchiveBatch(const QString &batch)
{
    if (!m_view || m_archiveThread || batch.isEmpty())
        return;
    QString directory, backupDirectory, error;
    if (!archiveLocations(&directory, &backupDirectory, &error)) {
        m_view->setProperty("feedback", tr("无法归档：%1。请检查系统设置中的归档目录。").arg(error));
        return;
    }
    const QString filename = QStringLiteral("batch-%1.db").arg(batch);
    const auto isTemporary = [](const QString &path) {
        const QString absolute = QDir::cleanPath(QDir(path).absolutePath());
        const QString temporary = QDir::cleanPath(QDir::tempPath());
        return absolute.compare(temporary, Qt::CaseInsensitive) == 0
            || absolute.startsWith(temporary + '/', Qt::CaseInsensitive);
    };
    m_view->setProperty("archivePreviewId", batch);
    m_view->setProperty("archivePreviewFile", QDir::toNativeSeparators(QDir(directory).filePath(filename)));
    m_view->setProperty("archivePreviewBackup", QDir::toNativeSeparators(QDir(backupDirectory).filePath(filename)));
    m_view->setProperty("archivePreviewTemporary", isTemporary(directory) || isTemporary(backupDirectory));
    QMetaObject::invokeMethod(m_view, "showArchiveConfirmation");
}

void HistoryView::openBatchArchive(const QString &batch)
{
    if (!m_view || m_archiveThread || batch.isEmpty())
        return;
    const auto path = ArchiveService::registeredPath(batch);
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        m_view->setProperty("feedback", tr("找不到归档文件，请使用“重新定位归档”选择原文件。"));
        return;
    }
    openArchive(QUrl::fromLocalFile(path));
}

void HistoryView::archiveBatch(const QString &batch)
{
    if (!m_view || m_archiveThread || batch.isEmpty())
        return;
    QString directory, backupDirectory, error;
    if (!archiveLocations(&directory, &backupDirectory, &error)) {
        m_view->setProperty("feedback", tr("无法归档：%1").arg(error));
        return;
    }
    if (!ArchiveService::registeredPath(batch).isEmpty()) {
        m_view->setProperty("feedback", tr("该主任务已归档"));
        return;
    }
    auto query = Database::instance()->prepare(
        QStringLiteral("SELECT sub_task_id FROM sub_task WHERE calib_task_id=? LIMIT 1"));
    query.addBindValue(batch);
    if (!query.exec() || !query.next()) return;
    const QString filename = QStringLiteral("batch-%1.db").arg(batch);
    m_view->setProperty("archiveStatus",tr("自动归档：正在生成副本、校验备份并转移批次明细"));
    startArchive(query.value(0).toString(),
        QUrl::fromLocalFile(QDir(directory).filePath(filename)), true,
        QDir(backupDirectory).filePath(filename));
}

void HistoryView::backupArchive(const QString &path, const QUrl &url)
{
    if (!m_view || !url.isLocalFile() || m_archiveThread) return;
    const QString target = url.toLocalFile();
    m_view->setProperty("archiveBusy", true);
    auto *worker = QThread::create([this, path, target] {
        QString error;
        const bool ok = ArchiveService::backup(path, target, &error);
        QMetaObject::invokeMethod(this, [this, ok, error] {
            if (m_view) m_view->setProperty("feedback",
                ok ? tr("归档备份已校验") : tr("归档备份失败：%1").arg(error));
        }, Qt::QueuedConnection);
    });
    worker->setParent(this);
    m_archiveThread = worker;
    connect(worker, &QThread::finished, this, [this] {
        m_archiveThread = nullptr;
        if (m_view) m_view->setProperty("archiveBusy", false);
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}

void HistoryView::openArchive(const QUrl &url)
{
    if (!m_view || !url.isLocalFile()) return;
    const QString path = url.toLocalFile();
    struct Result { bool ok = false; QString error; QString summary; QVariantList items; };
    auto result = std::make_shared<Result>();
    startReadTask(tr("正在校验归档并读取报告目录…"), [path, result] {
        ArchiveInfo info;
        if (!ArchiveService::verify(path, &info, &result->error)) return;
        Database archive(QUuid::createUuid().toString());
        if (!archive.openReadOnly(path)) { result->error = archive.lastError(); return; }
        for (const auto &id : info.subTaskIds) {
            SubTaskHistoryRow row;
            if (!SubTaskRepo::findHistoryById(id, &row, &archive)) {
                result->error = QStringLiteral("归档报告目录读取失败"); return;
            }
            result->items.append(QVariantMap{{"id", id}, {"reportNo", row.reportNo},
                {"serial", row.relaySn}, {"result", row.result}, {"slot", row.slot + 1}});
        }
        result->summary = QStringLiteral("批次 %1 · %2 份报告 · %3 条记录 · %4 MiB")
            .arg(info.batchId).arg(info.subTaskIds.size()).arg(info.recordCount)
            .arg(double(QFileInfo(path).size()) / (1024.0 * 1024.0), 0, 'f', 1);
        result->ok = true;
    }, [this, path, result] {
        if (!result->ok) { m_view->setProperty("feedback", tr("归档校验失败：%1").arg(result->error)); return; }
        m_view->setProperty("archivePath", path);
        m_view->setProperty("archiveSummary", result->summary);
        m_view->setProperty("archiveReports", result->items);
        m_view->setProperty("feedback", tr("归档校验完成"));
        QMetaObject::invokeMethod(m_view, "showArchive");
    });
}

void HistoryView::archiveDetail(const QString &path, const QString &subTaskId)
{
    if (!m_view || !m_metricService)
        return;
    auto *dialog = new TaskMetricDialog(m_metricService, subTaskId, false,
                                        m_view->window(), path);
    dialog->show();
}

void HistoryView::archiveExport(const QString &path, const QString &subTaskId, const QUrl &url)
{
    startReportExport(subTaskId, url, path);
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
