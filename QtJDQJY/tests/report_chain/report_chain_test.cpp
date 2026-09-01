/**
 * @file report_chain_test.cpp
 * @brief 型号—案例—子任务—报告持久化闭环测试。
 */
#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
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
    QCoreApplication app(argc, argv);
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

    Database::instance()->close();
    if (!require(Schema::ensureInitialized(dbPath, &error), error))
        return 11;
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
