/**
 * @file report_chain_test.cpp
 * @brief 型号—案例—子任务—报告持久化闭环测试。
 */
#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QThread>
#include <QEventLoop>
#include <QTimer>
#include <QSqlQuery>
#include <QTemporaryDir>

#include "model/CalibTask.h"
#include "model/RelayTestProfile.h"
#include "model/SubTask.h"
#include "persist/Database.h"
#include "persist/Schema.h"
#include "persist/Repository/CalibTaskRepo.h"
#include "persist/Repository/SubTaskMetricRuleRepo.h"
#include "persist/Repository/SubTaskRepo.h"
#include "service/TaskMetricService.h"
#include "persist/Repository/MeasureRecordRepo.h"
#include "service/ArchiveService.h"
#include "service/ReportService.h"
#include "service/HistoryService.h"
#include <QGuiApplication>
#include <QFile>
#include <QDir>

namespace {

bool require(bool value, const QString &message)
{
    if (!value)
        qCritical().noquote() << QStringLiteral("[FAIL]") << message;
    return value;
}

int firstId(const QString &table, const QString &column)
{
    QSqlQuery query = Database::instance()->exec(
        QStringLiteral("SELECT %1 FROM %2 ORDER BY %1 LIMIT 1")
            .arg(column, table));
    return query.next() ? query.value(0).toInt() : -1;
}

bool createLegacyV5Database(const QString &path)
{
    Database *db = Database::instance();
    if (!db->open(path))
        return false;
    const QStringList statements {
        QStringLiteral(
            "CREATE TABLE calib_task (calib_task_id TEXT PRIMARY KEY, task_no TEXT NOT NULL UNIQUE, "
            "relay_template_id INTEGER, relay_model TEXT, test_case_id INTEGER, operator TEXT, "
            "cycle_count INTEGER DEFAULT 1, progress INTEGER DEFAULT 0, pass_count INTEGER DEFAULT 0, "
            "fail_count INTEGER DEFAULT 0, start_time DATETIME, end_time DATETIME, "
            "status TEXT DEFAULT 'PENDING', created_at DATETIME DEFAULT CURRENT_TIMESTAMP, "
            "updated_at DATETIME DEFAULT CURRENT_TIMESTAMP)"),
        QStringLiteral(
            "CREATE TABLE sub_task (sub_task_id TEXT PRIMARY KEY, calib_task_id TEXT NOT NULL, "
            "test_case_id INTEGER, protocol_task_id INTEGER DEFAULT 0, relay_sn TEXT, "
            "slot INTEGER DEFAULT -1, cycle_count INTEGER DEFAULT 0, pass_count INTEGER DEFAULT 0, "
            "fail_count INTEGER DEFAULT 0, result TEXT DEFAULT 'PENDING', fail_items INTEGER DEFAULT 0, "
            "started_at DATETIME, finished_at DATETIME, created_at DATETIME DEFAULT CURRENT_TIMESTAMP)"),
        QStringLiteral(
            "INSERT INTO calib_task(calib_task_id,task_no,relay_model,cycle_count) "
            "VALUES('legacy-batch','LEGACY-001','旧型号',5)"),
        QStringLiteral(
            "INSERT INTO sub_task(sub_task_id,calib_task_id,relay_sn,result) "
            "VALUES('legacy-sub-task','legacy-batch','SN-OLD','ABORTED')"),
        QStringLiteral("PRAGMA user_version=5")
    };
    for (const QString &sql : statements) {
        QSqlQuery query = db->exec(sql);
        if (query.lastError().isValid()) {
            db->close();
            return false;
        }
    }
    db->close();
    return true;
}

} // namespace

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QTemporaryDir directory;
    if (!require(directory.isValid(), QStringLiteral("无法创建临时目录")))
        return 1;

    QString error;
    const QString dbPath = directory.filePath(QStringLiteral("report_chain.db"));
    if (!require(Schema::ensureInitialized(dbPath, &error), error))
        return 2;

    QSqlQuery version = Database::instance()->exec(QStringLiteral("PRAGMA user_version"));
    if (!require(version.next() && version.value(0).toInt() == 6,
                 QStringLiteral("数据库版本不是6")))
        return 3;

    const int templateId = firstId(QStringLiteral("relay_template"),
                                   QStringLiteral("relay_template_id"));
    const int caseId = firstId(QStringLiteral("test_case"),
                               QStringLiteral("test_case_id"));
    const int templateLinkId = firstId(QStringLiteral("template_item_link"),
                                       QStringLiteral("link_id"));
    if (!require(templateId > 0 && caseId > 0,
                 QStringLiteral("种子型号或案例不存在")))
        return 4;

    CalibTask batch;
    batch.setRelayTemplateId(templateId);
    batch.setRelayModel(QStringLiteral("执行型号"));
    batch.setTestCaseId(caseId);
    batch.setOperatorName(QStringLiteral("tester"));
    batch.setCycleCount(3);
    batch.setStatus(QStringLiteral("RUNNING"));
    batch.setStartTime(QDateTime::currentDateTime());
    if (!require(CalibTaskRepo::insert(&batch), QStringLiteral("批次写入失败")))
        return 5;

    SubTask task;
    task.setCalibTaskId(batch.id());
    task.setRelayTemplateId(templateId);
    task.setTestCaseId(caseId);
    task.setModelCodeSnapshot(QStringLiteral("MODEL-SNAP"));
    task.setModelNameSnapshot(QStringLiteral("执行型号"));
    task.setTestCaseNameSnapshot(QStringLiteral("执行案例"));
    task.setTestCaseVersionSnapshot(QStringLiteral("1.2"));
    task.setPlannedCycleCount(3);
    task.setSlot(2);
    const QString subTaskId = SubTaskRepo::insert(&task);
    if (!require(!subTaskId.isEmpty()
                 && task.reportNo().startsWith(QStringLiteral("RPT-")),
                 QStringLiteral("子任务或固定报告号生成失败")))
        return 6;

    RelayMetricRule rule;
    rule.linkId = templateLinkId;
    rule.itemBit = 6;
    rule.name = QStringLiteral("吸合时间");
    rule.channel = QStringLiteral("");
    rule.unit = QStringLiteral("ms");
    rule.hasMax = true;
    rule.maxValue = 20.0;
    rule.required = true;
    if (!require(SubTaskMetricRuleRepo::insertRules(subTaskId, {rule}),
                 QStringLiteral("指标规则快照写入失败")))
        return 7;

    SubTask reread;
    if (!require(SubTaskRepo::findById(subTaskId, &reread)
                 && reread.reportNo() == task.reportNo()
                 && reread.plannedCycleCount() == 3,
                 QStringLiteral("子任务固定字段回读不一致")))
        return 8;

    const QList<SubTaskMetricRuleRow> rules =
        SubTaskMetricRuleRepo::findBySubTask(subTaskId);
    if (!require(rules.size() == 1 && rules.first().maximum.has_value()
                 && rules.first().maximum.value() == 20.0,
                 QStringLiteral("规则快照回读不一致")))
        return 9;

    SubTaskHistoryRow history;
    if (!require(SubTaskRepo::findHistoryById(subTaskId, &history)
                 && history.reportNo == task.reportNo()
                 && history.testCaseId == caseId,
                 QStringLiteral("历史报告链查询失败")))
        return 10;

    TaskMetricService metricService;
    TaskMetricSnapshot metricSnapshot;
    if (!require(metricService.load(subTaskId, &metricSnapshot, &error)
                 && metricSnapshot.reportNo == task.reportNo()
                 && metricSnapshot.modelCode == QStringLiteral("MODEL-SNAP")
                 && metricSnapshot.testCaseName == QStringLiteral("执行案例")
                 && metricSnapshot.plannedCycleCount == 3
                 && metricSnapshot.profile.metrics.size() == 1
                 && metricSnapshot.profile.metrics.first().maxValue == 20.0,
                 QStringLiteral("统一任务详情快照读取失败：%1").arg(error)))
        return 16;

    MeasureRecord record;
    record.setSubTaskId(subTaskId);
    record.setCycleNo(1);
    record.setItemBit(6);
    record.setItemName(QStringLiteral("吸合时间"));
    record.setUnit(QStringLiteral("ms"));
    record.setChannel(QStringLiteral("G1"));
    record.setValue(12.0);
    record.setValid(true);
    record.setOutcome(TestOutcome::Pass);
    if (!require(MeasureRecordRepo::insert(&record)
                 && metricService.refresh(&metricSnapshot, &error)
                 && metricSnapshot.records.size() == 1
                 && metricService.refresh(&metricSnapshot, &error)
                 && metricSnapshot.records.size() == 1,
                 QStringLiteral("增量刷新丢失或重复了测量记录")))
        return 17;
    QSqlQuery finish = Database::instance()->prepare(
        "UPDATE sub_task SET result='PASS' WHERE sub_task_id=?");
    finish.addBindValue(subTaskId);
    QSqlQuery correction = Database::instance()->prepare(
        "UPDATE measure_record SET value=13 WHERE measure_record_id=?");
    correction.addBindValue(record.id());
    if (!require(finish.exec() && correction.exec()
                 && metricService.refresh(&metricSnapshot, &error)
                 && metricSnapshot.records.size() == 1
                 && metricSnapshot.records.first().value() == 13.0
                 && metricSnapshot.result == QStringLiteral("PASS"),
                 QStringLiteral("终态刷新未重新读取同数量修正记录")))
        return 18;

    const QString archivePath = directory.filePath(QStringLiteral("归档's/batch.db"));
    if (!require(!ArchiveService::create(dbPath, batch.id(), archivePath, &error),
                 QStringLiteral("运行中批次不应允许归档")))
        return 19;
    QSqlQuery completed = Database::instance()->prepare(
        "UPDATE calib_task SET status='COMPLETED' WHERE calib_task_id=?");
    completed.addBindValue(batch.id());
    if (!require(completed.exec()
                 && ArchiveService::create(dbPath, batch.id(), archivePath, &error),
                 QStringLiteral("归档生成失败：%1").arg(error)))
        return 20;
    ArchiveInfo archiveInfo;
    TaskMetricSnapshot archived;
    if (!require(ArchiveService::verify(archivePath, &archiveInfo, &error)
                 && archiveInfo.batchId == batch.id()
                 && archiveInfo.recordCount == 1
                 && ArchiveService::load(archivePath, subTaskId, &archived, &error)
                 && archived.records.size() == 1
                 && archived.records.first().value() == 13.0
                 && archived.reportNo == task.reportNo()
                 && archived.profile.metrics.size() == 1
                 && ArchiveService::create(dbPath, batch.id(), archivePath, &error)
                 && !ArchiveService::create(dbPath, QStringLiteral("other-batch"), archivePath, &error),
                 QStringLiteral("归档快照、计数或重复执行校验失败：%1").arg(error)))
        return 21;
    // 模拟文件已完成但尚未封存时进程退出，重试必须恢复同一批次。
    const QString recovered = directory.filePath(QStringLiteral("recovered.db"));
    if (!require(QFile::copy(archivePath, recovered + QStringLiteral(".partial"))
                 && ArchiveService::create(dbPath, batch.id(), recovered, &error),
                 QStringLiteral("未封存归档恢复失败：%1").arg(error)))
        return 22;
    Database readonly(QStringLiteral("archive-readonly-test"));
    if (!require(readonly.openReadOnly(archivePath)
                 && readonly.exec(QStringLiteral("DELETE FROM measure_record")).lastError().isValid(),
                 QStringLiteral("归档连接必须禁止写入")))
        return 23;
    readonly.close();
    QSqlQuery changeSource = Database::instance()->prepare(
        "UPDATE measure_record SET value=99 WHERE measure_record_id=?");
    changeSource.addBindValue(record.id());
    if (!require(changeSource.exec()
                 && ArchiveService::load(archivePath, subTaskId, &archived, &error)
                 && archived.records.first().value() == 13.0,
                 QStringLiteral("归档结果受到主库后续修改影响")))
        return 24;
    const QString damaged = directory.filePath(QStringLiteral("damaged.db"));
    QFile badFile(damaged);
    if (!require(badFile.open(QIODevice::WriteOnly), QStringLiteral("无法创建损坏归档样本")))
        return 27;
    badFile.write("not a sqlite database");
    badFile.close();
    if (!require(!ArchiveService::verify(damaged, nullptr, &error),
                 QStringLiteral("损坏归档必须被拒绝")))
        return 25;

    Database::instance()->close();
    if (!require(ArchiveService::load(archivePath, subTaskId, &archived, &error)
                 && Schema::ensureInitialized(dbPath, &error), error))
        return 11;
    ReportService exporter;
    const QString pdf = directory.filePath(QStringLiteral("archived.pdf"));
    if (!require(exporter.generateHtml(subTaskId, archivePath).contains(task.reportNo())
                 && exporter.exportPdf(subTaskId, pdf, archivePath)
                 && QFileInfo(pdf).size() > 0,
                 QStringLiteral("归档报告HTML或PDF导出失败")))
        return 26;
    CalibTask largeBatch;
    largeBatch.setRelayTemplateId(templateId);
    largeBatch.setTestCaseId(caseId);
    largeBatch.setCycleCount(1000);
    largeBatch.setStatus(QStringLiteral("COMPLETED"));
    if (!require(CalibTaskRepo::insert(&largeBatch), QStringLiteral("压力批次创建失败")))
        return 28;
    QString sampleSubTask;
    for (int slot = 0; slot < 8; ++slot) {
        SubTask largeTask;
        largeTask.setCalibTaskId(largeBatch.id());
        largeTask.setRelayTemplateId(templateId);
        largeTask.setTestCaseId(caseId);
        largeTask.setPlannedCycleCount(1000);
        largeTask.setSlot(slot);
        const QString id = SubTaskRepo::insert(&largeTask);
        sampleSubTask = id;
        if (!require(!id.isEmpty()
                     && SubTaskRepo::markFinished(id, QStringLiteral("PASS"), 1000, 0, 0)
                     && SubTaskMetricRuleRepo::insertRules(id, {rule}),
                     QStringLiteral("压力子任务创建失败")))
            return 29;
        auto populate = Database::instance()->prepare(
            "WITH RECURSIVE cycles(n) AS (SELECT 1 UNION ALL SELECT n+1 FROM cycles WHERE n<1000),"
            "channels(n) AS (SELECT 1 UNION ALL SELECT n+1 FROM channels WHERE n<24)"
            " INSERT INTO measure_record(sub_task_id,cycle_no,item_bit,item_name,unit,channel,value,valid,result,slot)"
            " SELECT ?,cycles.n,6,'吸合时间','ms','G'||channels.n,12,1,'PASS',?"
            " FROM cycles CROSS JOIN channels");
        populate.addBindValue(id);
        populate.addBindValue(slot);
        if (!require(populate.exec(), QStringLiteral("压力记录生成失败")))
            return 30;
    }
    const QString largeArchive = directory.filePath(QStringLiteral("large.db"));
    QString candidateError;
    if (!require(ArchiveService::nextCandidate(1, &candidateError).isEmpty(),
                 QStringLiteral("近期批次不应自动归档")))
        return 43;
    auto age = Database::instance()->prepare(
        "UPDATE calib_task SET end_time=datetime('now','-60 days'),"
        "created_at=datetime('now','-60 days') WHERE calib_task_id=?");
    age.addBindValue(largeBatch.id());
    if (!require(age.exec()
                 && ArchiveService::nextCandidate(30, &candidateError) == largeBatch.id(),
                 QStringLiteral("未选择保留期外批次")))
        return 44;
    QElapsedTimer timing;
    timing.start();
    if (!require(ArchiveService::create(dbPath, largeBatch.id(), largeArchive, &error)
                 && ArchiveService::verify(largeArchive, &archiveInfo, &error)
                 && archiveInfo.subTaskIds.size() == 8 && archiveInfo.recordCount == 192000
                 && ArchiveService::load(largeArchive, sampleSubTask, &archived, &error)
                 && archived.records.size() == 24000,
                 QStringLiteral("八工位千轮归档校验失败：%1").arg(error)))
        return 31;
    qInfo() << "[PASS] archive 8x1000x24 records"
            << "elapsed_ms=" << timing.elapsed()
            << "bytes=" << QFileInfo(largeArchive).size();
    const QString backupPath = directory.filePath(QStringLiteral("backup/large.db"));
    if (!require(ArchiveService::backup(largeArchive, backupPath, &error)
                 && ArchiveService::backup(largeArchive, backupPath, &error)
                 && !ArchiveService::backup(largeArchive, largeArchive, &error)
                 && !ArchiveService::backup(archivePath, backupPath, &error)
                 && ArchiveService::verify(backupPath, nullptr, &error),
                 QStringLiteral("归档备份、重复校验或冲突保护失败：%1").arg(error)))
        return 45;
    if (!require(!ArchiveService::relocate(dbPath, batch.id(), archivePath, &error),
                 QStringLiteral("旧归档与主库不一致时应禁止清理")))
        return 32;
    auto busy = Database::instance()->prepare(
        "UPDATE calib_task SET status='RUNNING' WHERE calib_task_id=?");
    busy.addBindValue(batch.id());
    if (!require(busy.exec()
                 && !ArchiveService::relocate(dbPath, largeBatch.id(), largeArchive, &error)
                 && ArchiveService::nextCandidate(30, &candidateError).isEmpty()
                 && ArchiveService::registeredPath(largeBatch.id()).isEmpty(),
                 QStringLiteral("其他试验运行期间必须推迟主库清理")))
        return 40;
    auto idle = Database::instance()->prepare(
        "UPDATE calib_task SET status='COMPLETED' WHERE calib_task_id=?");
    idle.addBindValue(batch.id());
    if (!require(idle.exec(), QStringLiteral("无法恢复空闲状态"))) return 41;
    auto trigger = Database::instance()->exec(QStringLiteral(
        "CREATE TRIGGER fail_archive_cleanup BEFORE DELETE ON measure_record"
        " BEGIN SELECT RAISE(ABORT,'injected cleanup failure'); END"));
    if (!require(!trigger.lastError().isValid()
                 && !ArchiveService::relocate(dbPath, largeBatch.id(), largeArchive, &error)
                 && ArchiveService::registeredPath(largeBatch.id()).isEmpty()
                 && MeasureRecordRepo::findBySubTask(sampleSubTask).size() == 24000,
                 QStringLiteral("清理失败后位置目录与测量记录必须一起回滚")))
        return 33;
    Database::instance()->exec(QStringLiteral("DROP TRIGGER fail_archive_cleanup"));
    if (!require(ArchiveService::relocate(dbPath, largeBatch.id(), largeArchive, &error)
                 && ArchiveService::relocate(dbPath, largeBatch.id(), largeArchive, &error)
                 && MeasureRecordRepo::findBySubTask(sampleSubTask).isEmpty()
                 && SubTaskMetricRuleRepo::findBySubTask(sampleSubTask).isEmpty()
                 && metricService.load(sampleSubTask, &archived, &error)
                 && archived.records.size() == 24000
                 && exporter.generateHtml(sampleSubTask).contains(archived.reportNo),
                 QStringLiteral("归档切换、重复执行或透明读取失败：%1").arg(error)))
        return 34;
    const auto historyRows = SubTaskRepo::findHistoryPage(
        {}, {}, {}, {}, {}, {}, {}, {}, 0, 100);
    bool archivedRowFound = false;
    bool liveRowFound = false;
    for (const auto &historyRow : historyRows) {
        if (historyRow.subTaskId == sampleSubTask) archivedRowFound = historyRow.archived;
        if (historyRow.subTaskId == subTaskId) liveRowFound = !historyRow.archived;
    }
    if (!require(archivedRowFound && liveRowFound,
                 QStringLiteral("分页列表必须同时返回归档与主库报告状态"))) return 46;
    // Exercise transparent archive routing and PDF rendering using only worker-owned connections.
    bool backgroundOk = false;
    QEventLoop backgroundLoop;
    int uiTicks = 0;
    QTimer heartbeat;
    QObject::connect(&heartbeat, &QTimer::timeout, &backgroundLoop, [&] { ++uiTicks; });
    heartbeat.start(1);
    const QString backgroundPdf = directory.filePath(QStringLiteral("background.pdf"));
    auto *reader = QThread::create([&] {
        Database local(QStringLiteral("report-background-test"));
        if (!local.openReadOnly(dbPath)) return;
        ReportService service;
        const QString company = QStringLiteral("后台测试公司");
        const QString html = service.generateHtml(sampleSubTask, {}, &local, company);
        backgroundOk = html.contains(company) && html.contains(archived.reportNo)
            && service.exportPdf(subTaskId, backgroundPdf, archivePath, &local, company);
        Database writer(QStringLiteral("relink-background-test"));
        QString relinkError;
        backgroundOk = backgroundOk && writer.open(dbPath)
            && ArchiveService::relink(largeBatch.id(), largeArchive, &relinkError, &writer);
    });
    QObject::connect(reader, &QThread::finished, &backgroundLoop, &QEventLoop::quit);
    reader->start();
    backgroundLoop.exec();
    reader->wait();
    delete reader;
    if (!require(backgroundOk && uiTicks > 0 && QFileInfo(backgroundPdf).size() > 0,
                 QStringLiteral("后台归档读取/PDF导出失败或阻塞主线程"))) return 47;
    auto remaining = Database::instance()->prepare(
        "SELECT (SELECT COUNT(*) FROM measure_record WHERE sub_task_id IN"
        " (SELECT sub_task_id FROM sub_task WHERE calib_task_id=?)),"
        "(SELECT COUNT(*) FROM sub_task WHERE calib_task_id=?)");
    remaining.addBindValue(largeBatch.id());
    remaining.addBindValue(largeBatch.id());
    if (!require(remaining.exec() && remaining.next()
                 && remaining.value(0).toInt() == 0 && remaining.value(1).toInt() == 8
                 && MeasureRecordRepo::findBySubTask(subTaskId).size() == 1,
                 QStringLiteral("清理必须覆盖整批明细并保留目录及其他批次")))
        return 42;
    if (!require(!SubTaskRepo::removeById(sampleSubTask)
                 && !ArchiveService::create(dbPath, largeBatch.id(),
                       directory.filePath(QStringLiteral("empty-copy.db")), &error),
                 QStringLiteral("已归档报告目录不应被删除或生成空副本")))
        return 38;
    auto lateRule = Database::instance()->prepare(QStringLiteral(
        "INSERT INTO sub_task_metric_rule(sub_task_id,item_bit,item_name,channel,unit,required)"
        " VALUES(?,6,'late','','ms',1)"));
    lateRule.addBindValue(sampleSubTask);
    if (!require(!lateRule.exec(), QStringLiteral("数据库必须禁止向归档任务追加规则")))
        return 39;
    MeasureRecord lateRecord;
    lateRecord.setSubTaskId(sampleSubTask);
    lateRecord.setCycleNo(1001);
    lateRecord.setItemBit(6);
    lateRecord.setItemName(QStringLiteral("吸合时间"));
    if (!require(!MeasureRecordRepo::insert(&lateRecord),
                 QStringLiteral("已归档批次必须拒绝迟到测量写入")))
        return 35;
    Database::instance()->close();
    if (!require(Schema::ensureInitialized(dbPath, &error)
                 && metricService.load(sampleSubTask, &archived, &error)
                 && archived.records.size() == 24000,
                 QStringLiteral("重启后归档位置未恢复")))
        return 36;
    const QString moved = directory.filePath(QStringLiteral("moved-large.db"));
    QString resolved;
    if (!require(QFile::rename(largeArchive, moved)
                 && !HistoryService().deleteRecord(sampleSubTask, &error)
                 && error.contains(QStringLiteral("只读"))
                 && !ArchiveService::resolve(sampleSubTask, &resolved, &error)
                 && !metricService.load(sampleSubTask, &archived, &error)
                 && ArchiveService::relink(largeBatch.id(), moved, &error)
                 && metricService.load(sampleSubTask, &archived, &error)
                 && archived.records.size() == 24000,
                 QStringLiteral("归档丢失检测或重新定位失败：%1").arg(error)))
        return 37;
    if (!require(QFile::remove(moved)
                 && !ArchiveService::resolve(sampleSubTask, &resolved, &error)
                 && ArchiveService::relink(largeBatch.id(), backupPath, &error)
                 && metricService.load(sampleSubTask, &archived, &error)
                 && archived.records.size() == 24000
                 && ArchiveService::nextCandidate(30, &candidateError).isEmpty(),
                 QStringLiteral("备份恢复或已归档批次排除失败：%1").arg(error)))
        return 46;
    qInfo() << "[PASS] archive relocation rollback, restart, routing and relink";
    SubTask preserved;
    if (!require(SubTaskRepo::findById(subTaskId, &preserved)
                 && preserved.reportNo() == task.reportNo(),
                 QStringLiteral("当前结构重复启动错误删除了业务数据")))
        return 12;
    Database::instance()->close();

    const QString legacyPath = directory.filePath(QStringLiteral("legacy_v5.db"));
    if (!require(createLegacyV5Database(legacyPath),
                 QStringLiteral("无法创建旧结构覆盖测试库")))
        return 13;
    if (!require(Schema::ensureInitialized(legacyPath, &error), error))
        return 14;
    QSqlQuery discarded = Database::instance()->exec(QStringLiteral(
        "SELECT 1 FROM sub_task WHERE sub_task_id='legacy-sub-task'"));
    QSqlQuery rebuiltVersion = Database::instance()->exec(
        QStringLiteral("PRAGMA user_version"));
    QSqlQuery currentTable = Database::instance()->exec(QStringLiteral(
        "SELECT 1 FROM sqlite_master WHERE type='table' "
        "AND name='sub_task_metric_rule'"));
    if (!require(!discarded.next()
                 && rebuiltVersion.next() && rebuiltVersion.value(0).toInt() == 6
                 && currentTable.next(),
                 QStringLiteral("旧开发库未按当前结构覆盖重建")))
        return 15;

    qInfo().noquote() << QStringLiteral("[PASS] report_chain_test %1")
                             .arg(task.reportNo());
    Database::instance()->close();
    return 0;
}
