/**
 * @file persist_smoke_test.cpp
 * @brief 持久层最小回归测试：迁移、外键、事务与任务父子关系。
 */
#include "model/CalibTask.h"
#include "model/MeasureRecord.h"
#include "model/SubTask.h"
#include "persist/Database.h"
#include "persist/Repository/CalibTaskRepo.h"
#include "persist/Repository/MeasureRecordRepo.h"
#include "persist/Repository/SubTaskRepo.h"
#include "service/AuthService.h"
#include "persist/Schema.h"
#include "persist/TransactionGuard.h"

#include <QCoreApplication>
#include <QDebug>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>

namespace {

bool expect(bool condition, const QString &message)
{
    if (condition)
        return true;
    qCritical().noquote() << QStringLiteral("[失败] %1").arg(message);
    return false;
}

int scalarInt(Database *database, const QString &sql)
{
    QSqlQuery query = database->exec(sql);
    return query.next() ? query.value(0).toInt() : -1;
}

QString scalarText(Database *database, const QString &sql)
{
    QSqlQuery query = database->exec(sql);
    return query.next() ? query.value(0).toString() : QString();
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication application(argc, argv);
    QTemporaryDir temporaryDirectory;
    if (!expect(temporaryDirectory.isValid(), QStringLiteral("无法创建临时目录")))
        return 1;

    QString error;
    const QString databasePath = temporaryDirectory.filePath(QStringLiteral("persist_test.db"));
    if (!expect(Schema::ensureInitialized(databasePath, &error), error))
        return 2;
    if (!expect(Schema::ensureInitialized(databasePath, &error),
                QStringLiteral("数据库初始化必须可重复执行：%1").arg(error)))
        return 3;

    Database *database = Database::instance();
    if (!expect(scalarInt(database, QStringLiteral("PRAGMA foreign_keys")) == 1,
                QStringLiteral("外键约束未启用")))
        return 4;
    if (!expect(scalarInt(database, QStringLiteral("PRAGMA user_version")) == 6,
                QStringLiteral("数据库版本不是6")))
        return 5;
    if (!expect(scalarInt(database, QStringLiteral("SELECT COUNT(*) FROM template_item")) == 12,
                QStringLiteral("指标字典应包含bit0~bit11共12项")))
        return 6;
    if (!expect(AuthService::instance()->login(QStringLiteral("admin"),
                                               QStringLiteral("admin123")).isValid(),
                QStringLiteral("默认管理员账号admin/admin123无法登录")))
        return 19;

    const int relayTemplateId = scalarInt(
        database,
        QStringLiteral("SELECT relay_template_id FROM relay_template ORDER BY relay_template_id LIMIT 1"));
    const int testCaseId = scalarInt(
        database,
        QStringLiteral("SELECT test_case_id FROM test_case ORDER BY test_case_id LIMIT 1"));
    if (!expect(relayTemplateId > 0 && testCaseId > 0,
                QStringLiteral("种子型号或测试案例不存在")))
        return 6;

    {
        TransactionGuard transaction(database);
        if (!expect(transaction.active(), QStringLiteral("无法开启回滚测试事务")))
            return 7;
        QSqlQuery query = database->exec(
            QStringLiteral("INSERT INTO system_config(key,value) VALUES('rollback_test','1')"));
        if (!expect(!query.lastError().isValid(), query.lastError().text()))
            return 8;
    }
    if (!expect(scalarInt(database,
                         QStringLiteral("SELECT COUNT(*) FROM system_config "
                                        "WHERE key='rollback_test'")) == 0,
                QStringLiteral("TransactionGuard 析构时没有回滚")))
        return 9;

    CalibTask batchTask;
    batchTask.setRelayTemplateId(relayTemplateId);
    batchTask.setRelayModel(QStringLiteral("JZC32F-24DC"));
    batchTask.setTestCaseId(testCaseId);
    batchTask.setCycleCount(1);
    batchTask.setStartTime(QDateTime::currentDateTime());
    if (!expect(CalibTaskRepo::insert(&batchTask), QStringLiteral("批次任务写入失败")))
        return 10;

    /* 一条calib_task固定创建8个卡槽sub_task，验证产品的批次父子结构。 */
    SubTask subTasks[8];
    for (int slot = 0; slot < 8; ++slot) {
        subTasks[slot].setCalibTaskId(batchTask.id());
        subTasks[slot].setRelayTemplateId(relayTemplateId);
        subTasks[slot].setTestCaseId(testCaseId);
        subTasks[slot].setPlannedCycleCount(2);
        subTasks[slot].setProtocolTaskId(0x12345678U + static_cast<quint32>(slot));
        subTasks[slot].setRelaySn(QStringLiteral("SMOKE-%1").arg(slot + 1, 3, 10, QLatin1Char('0')));
        subTasks[slot].setSlot(slot);
        if (!expect(!SubTaskRepo::insert(&subTasks[slot]).isEmpty(),
                    QStringLiteral("卡槽%1子任务写入失败").arg(slot + 1)))
            return 11;
    }
    if (!expect(scalarInt(database,
                          QStringLiteral("SELECT COUNT(*) FROM sub_task WHERE calib_task_id='%1'")
                              .arg(batchTask.id())) == 8,
                QStringLiteral("批次任务必须关联8个卡槽子任务")))
        return 15;

    MeasureRecord measurement;
    measurement.setSubTaskId(subTasks[0].id());
    measurement.setCycleNo(1);
    measurement.setItemBit(0);
    measurement.setItemName(QStringLiteral("线圈功率"));
    measurement.setUnit(QStringLiteral("W"));
    measurement.setMaximum(1.0);
    measurement.setValue(0.75);
    measurement.setValid(true);
    measurement.setOutcome(TestOutcome::Pass);
    measurement.setSlot(0);
    measurement.setTimestampUs(1234U);
    if (!expect(MeasureRecordRepo::insert(&measurement),
                QStringLiteral("测量记录写入失败")))
        return 12;

    /* 同一卡槽写入第二轮记录，验证每槽多轮measure_record不会相互覆盖。 */
    MeasureRecord secondCycleMeasurement = measurement;
    secondCycleMeasurement.setId(0);
    secondCycleMeasurement.setCycleNo(2);
    secondCycleMeasurement.setValue(0.76);
    secondCycleMeasurement.setTimestampUs(2234U);
    if (!expect(MeasureRecordRepo::insert(&secondCycleMeasurement)
                    && scalarInt(database,
                                 QStringLiteral("SELECT COUNT(*) FROM measure_record "
                                                "WHERE sub_task_id='%1'")
                                     .arg(subTasks[0].id())) == 2,
                QStringLiteral("同一卡槽多轮测量记录写入失败")))
        return 18;

    MeasureRecord storedMeasurement;
    if (!expect(MeasureRecordRepo::findById(measurement.id(), &storedMeasurement)
                    && storedMeasurement.itemBit() == 0
                    && storedMeasurement.valid()
                    && storedMeasurement.outcome() == TestOutcome::Pass,
                QStringLiteral("测量记录读回内容不正确")))
        return 13;

    SubTask orphanTask;
    orphanTask.setCalibTaskId(QStringLiteral("missing-parent"));
    if (!expect(SubTaskRepo::insert(&orphanTask).isEmpty(),
                QStringLiteral("外键未拒绝孤立子任务")))
        return 14;

    /* 实际流程收到启动应答后才进入运行状态，测试也要经过同一状态转换。 */
    if (!expect(SubTaskRepo::markStarted(subTasks[0].id())
                    && CalibTaskRepo::markRunning(batchTask.id())
                    && SubTaskRepo::markFinished(subTasks[0].id(), QStringLiteral("PASS"), 2, 0, 0)
                    && CalibTaskRepo::refreshSummary(batchTask.id())
                    && scalarText(database,
                                  QStringLiteral("SELECT status FROM calib_task WHERE calib_task_id='%1'")
                                      .arg(batchTask.id())) == QStringLiteral("RUNNING"),
                QStringLiteral("首个卡槽完成后主任务不应提前结束")))
        return 16;
    for (int slot = 1; slot < 8; ++slot) {
        if (!expect(SubTaskRepo::markAborted(subTasks[slot].id()),
                    QStringLiteral("卡槽%1终止状态写入失败").arg(slot + 1)))
            return 17;
    }
    if (!expect(CalibTaskRepo::refreshSummary(batchTask.id())
                    && scalarText(database,
                                  QStringLiteral("SELECT status FROM calib_task WHERE calib_task_id='%1'")
                                      .arg(batchTask.id())) == QStringLiteral("COMPLETED")
                    && scalarInt(database,
                                 QStringLiteral("SELECT pass_count FROM calib_task WHERE calib_task_id='%1'")
                                     .arg(batchTask.id())) == 1
                    && scalarInt(database,
                                 QStringLiteral("SELECT fail_count FROM calib_task WHERE calib_task_id='%1'")
                                     .arg(batchTask.id())) == 7,
                QStringLiteral("全部卡槽结束后主任务汇总不正确")))
        return 17;

    /* SQLite CURRENT_TIMESTAMP 写入的是 UTC：读回必须是本地时间，且当天记录要能被当天筛选命中。 */
    {
        SubTask finished;
        SubTaskHistoryRow history;
        const QDateTime now = QDateTime::currentDateTime();
        const auto nearNow = [now](const QDateTime &time) {
            return time.isValid() && qAbs(time.secsTo(now)) < 120;
        };
        if (!expect(SubTaskRepo::findById(subTasks[0].id(), &finished)
                        && SubTaskRepo::findHistoryById(subTasks[0].id(), &history)
                        && nearNow(finished.startedAt()) && nearNow(finished.finishedAt())
                        && nearNow(history.startedAt) && nearNow(history.finishedAt),
                    QStringLiteral("子任务开始/结束时间读回不是本地时间：%1 → %2")
                        .arg(history.startedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")),
                             history.finishedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")))))
            return 20;
        /* 槽位 0 的 started_at 是 CURRENT_TIMESTAMP 文本，其余槽位回落到 C++ 写入的 created_at，两种格式都要命中。 */
        const QDate day = history.startedAt.date();
        const QDateTime dayStart(day, QTime(0, 0));
        const QDateTime dayEnd(day, QTime(23, 59, 59, 999));
        const auto count = [&dayStart, &dayEnd](const QDateTime &from, const QDateTime &to) {
            return SubTaskRepo::countHistory(QString(), QString(), QString(), QString(), QString(),
                                             from, to, QString());
        };
        if (!expect(count(dayStart, dayEnd) == 8, QStringLiteral("按记录当天筛选应命中 8 条记录")))
            return 21;
        if (!expect(count(dayStart, QDateTime()) == 8 && count(QDateTime(), dayEnd) == 8
                        && count(dayStart.addDays(-1), dayStart.addMSecs(-1)) == 0
                        && count(dayEnd.addMSecs(1), QDateTime()) == 0,
                    QStringLiteral("时间筛选边界不正确（仅起始/仅结束/前一天/之后）")))
            return 22;
    }

    // 测试结束前主动关闭SQLite及WAL文件，保证临时目录能够被完整回收。
    database->close();
    qInfo() << "[通过] 持久层迁移、事务、外键和任务父子关系验证完成";
    return 0;
}
