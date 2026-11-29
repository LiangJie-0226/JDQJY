/** @file shared_power_test.cpp @brief 共享电源编排验证。作者 Liangjie，2026-11-26。 */
#include <QtTest>
#include <QTemporaryDir>
#include <QTcpSocket>
#include <QHostAddress>
#include "service/RelayTestWorkflowService.h"
#include "service/RelayTestCommandService.h"
#include "service/PowerSupplyService.h"
#include "comm/DeviceConnectionService.h"
#include "persist/Schema.h"
#include "persist/Database.h"
#include "persist/Repository/CalibTaskRepo.h"
#include "persist/Repository/SubTaskRepo.h"
#include "persist/Repository/MeasureRecordRepo.h"
#include "model/CalibTask.h"
#include "model/SubTask.h"
#include "service/MeasurementWriter.h"
#include <QSqlQuery>
#include <QElapsedTimer>

// 用可控电源替身核对调度次数；不连接真实串口，也不证明硬件到压性能。
PowerSupplyService::PowerSupplyService(int slot, QObject *parent) : QObject(parent), m_slot(slot) {}
int PowerSupplyService::slot() const { return m_slot; }
void PowerSupplyService::reloadSettings() { setProperty("reloads", property("reloads").toInt()+1); }
bool PowerSupplyService::prepareVoltage(double v) {
    setProperty("prepares", property("prepares").toInt()+1);
    setProperty("target", v);
    return true;
}
void PowerSupplyService::cancelPreparation() {}
bool PowerSupplyService::disableOutput() {
    setProperty("offs", property("offs").toInt()+1); return true;
}
double PowerSupplyService::measuredVoltage() const { return 0; }

class SharedPowerWorkflowTest : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    static RelayTestProfile profile() {
        RelayTestProfile p;
        p.caseRule.mode = RelayCaseRule::Mode::StepUp;
        p.caseRule.startVoltageMv = 1000;
        p.caseRule.maxVoltageMv = 3000;
        p.caseRule.stepVoltageMv = 1000;
        p.caseRule.stableTimeMs = 10;
        RelayWorkflowStep step; step.order = 7; step.code = "LOOP_STEP_VOLTAGE";
        p.workflow.steps.append(step);
        return p;
    }
    static void seed(RelayTestWorkflowService &w) {
        w.m_powerSlots = {0,1};
        for (int slot : {0,1}) {
            RelayTestWorkflowService::ActiveTaskContext active;
            active.slot = slot; active.profile = profile();
            w.m_activeTasks.insert(quint32(slot+1), active);
            w.beginSweep(slot, quint32(slot+1), active.profile.caseRule);
        }
    }
    static QPair<QString, QString> makeTask(int cycles = 1, int slot = 0) {
        CalibTask batch;
        batch.setRelayModel(QStringLiteral("writer-test"));
        batch.setOperatorName(QStringLiteral("tester"));
        batch.setCycleCount(cycles);
        batch.setStatus(QStringLiteral("RUNNING"));
        if (!CalibTaskRepo::insert(&batch)) return {};
        SubTask task;
        task.setCalibTaskId(batch.id());
        task.setSlot(slot);
        task.setPlannedCycleCount(cycles);
        return {batch.id(), SubTaskRepo::insert(&task)};
    }
    static MeasureRecord measurement(const QString &task, int cycle = 1) {
        MeasureRecord record;
        record.setSubTaskId(task); record.setCycleNo(cycle);
        record.setItemBit(0); record.setItemName(QStringLiteral("线圈功率"));
        record.setUnit(QStringLiteral("W")); record.setValue(1.0);
        record.setValid(true); record.setOutcome(TestOutcome::Pass);
        return record;
    }
private slots:
    void initTestCase() {
        QVERIFY(m_dir.isValid());
        QString error;
        QVERIFY2(Schema::ensureInitialized(m_dir.filePath("test.db"), &error), qPrintable(error));
    }
    void compatibility() {
        auto a = profile(), b = a;
        QVERIFY(RelayTestWorkflowService::compatibleProfiles(a,b));
        b.dutSerial = "another";
        QVERIFY(RelayTestWorkflowService::compatibleProfiles(a,b));
        b.caseRule.ratedVoltageMv++;
        QVERIFY(!RelayTestWorkflowService::compatibleProfiles(a,b));
        b = a; b.caseRule.stepVoltageMv = 0;
        QVERIFY(!RelayTestWorkflowService::compatibleProfiles(b,b));
        b = a; b.workflow.steps[0].state = 1;
        QVERIFY(!RelayTestWorkflowService::compatibleProfiles(a,b));
    }
    void rejectBeforePower() {
        DeviceConnectionService conn; RelayTestCommandService cmd(&conn);
        PowerSupplyService power(0);
        RelayTestWorkflowService w(&conn,&cmd,{&power});
        auto a = profile(), b = a; b.caseRule.maxVoltageMv++;
        QSignalSpy failed(&w,&RelayTestWorkflowService::testStartFailed);
        QVERIFY(!w.startBatch({0,1},{a,b}));
        QCOMPARE(failed.count(),2);
        QCOMPARE(power.property("prepares").toInt(),0);
    }
    void barrierAndOneVoltagePerPoint() {
        PowerSupplyService power(0);
        RelayTestWorkflowService w(nullptr,nullptr,{&power}); seed(w);
        BacpRelayTestCodec::StateChanged state;
        state.taskId=1; state.state=6; state.stepOrder=7;
        w.handleStateChanged(0,state);
        QCOMPARE(power.property("prepares").toInt(),0);
        state.taskId=2; w.handleStateChanged(1,state);
        QCOMPARE(power.property("prepares").toInt(),1);
        QCOMPARE(power.property("target").toDouble(),1.0);
        emit power.voltageReady(1.0,1.0);
        emit power.voltageReady(1.0,1.0);
        QTRY_COMPARE(power.property("prepares").toInt(),2);
        QCOMPARE(power.property("target").toDouble(),2.0);
        // 未到压不允许继续推进；重复回调不能产生两次驻留。
        QTest::qWait(30);
        QCOMPARE(power.property("prepares").toInt(),2);
        QCOMPARE(power.property("offs").toInt(),0);
    }
    void localReleaseKeepsOtherSlotPowered() {
        PowerSupplyService power(0);
        RelayTestWorkflowService w(nullptr,nullptr,{&power}); seed(w);
        w.clearSweepForSlot(0);
        QVERIFY(!w.releasePowerForSlot(0));
        QCOMPARE(power.property("offs").toInt(),0);
        QCOMPARE(w.m_powerSlots,QSet<int>({1}));
        w.clearSweepForSlot(1);
        QVERIFY(w.releasePowerForSlot(1));
        QCOMPARE(power.property("offs").toInt(),1);
    }
    void commonFailureInvalidatesDwell() {
        DeviceConnectionService conn; RelayTestCommandService cmd(&conn);
        PowerSupplyService power(0);
        RelayTestWorkflowService w(&conn,&cmd,{&power}); seed(w);
        w.m_sweepReadySlots={0,1}; w.tryBeginSharedSweep();
        emit power.voltageReady(1,1);
        QSignalSpy finished(&w,&RelayTestWorkflowService::testFinished);
        emit power.errorOccurred("serial failure");
        QVERIFY(w.m_powerSlots.isEmpty()); QVERIFY(w.m_activeTasks.isEmpty());
        QCOMPARE(finished.count(),2);
        QCOMPARE(power.property("offs").toInt(),1);
        QTest::qWait(30);
        QCOMPARE(power.property("prepares").toInt(),1);
        emit power.preparationFailed("late failure");
        QCOMPARE(power.property("offs").toInt(),1);
    }
    void divergentRuntimeRequestsStopGroup() {
        DeviceConnectionService conn; RelayTestCommandService cmd(&conn);
        PowerSupplyService power(0);
        RelayTestWorkflowService w(&conn,&cmd,{&power}); seed(w);
        w.m_activeSweeps.clear();
        BacpRelayTestCodec::PowerRequest req;
        req.taskId=1; req.requestId=1; req.targetVoltageMv=1000; req.timeoutMs=1000;
        w.handlePowerRequest(0,req);
        QCOMPARE(power.property("prepares").toInt(),0);
        req.taskId=2; req.targetVoltageMv=2000; w.handlePowerRequest(1,req);
        QVERIFY(w.m_groupFailed);
        QCOMPARE(power.property("offs").toInt(),1);
        QCOMPARE(power.property("prepares").toInt(),0);
    }
    void writerCapacityRollbackAndExitDrain() {
        const auto task = makeTask(); QVERIFY(!task.second.isEmpty());
        const auto path = Database::instance()->filePath();
        {
            MeasurementWriter writer(path, nullptr, 2, 2, 1000);
            QVERIFY(writer.enqueue(measurement(task.second)));
            QVERIFY(writer.enqueue(measurement(task.second)));
            QVERIFY(!writer.enqueue(measurement(task.second)));
            QCOMPARE(writer.pendingCount(), 2);
            bool done = false;
            writer.afterDrained(task.second, [&](bool ok) { done = ok; });
            QVERIFY(!done);
            QTRY_VERIFY(done);
            QCOMPARE(writer.pendingCount(), 0);
        }
        QCOMPARE(MeasureRecordRepo::findBySubTask(task.second).size(), 2);
        {
            MeasurementWriter writer(path, nullptr, 32, 32, 1000);
            QVERIFY(writer.enqueue(measurement(task.second)));
            // No event processing before destruction: the buffered tail must still commit.
        }
        QCOMPARE(MeasureRecordRepo::findBySubTask(task.second).size(), 3);
        const auto failedTask = makeTask(); QVERIFY(!failedTask.second.isEmpty());
        {
            MeasurementWriter writer(path, nullptr, 8, 8, 1000);
            QSignalSpy errors(&writer, &MeasurementWriter::writeFailed);
            QVERIFY(writer.enqueue(measurement(failedTask.second)));
            auto invalid = measurement(failedTask.second); invalid.setItemBit(99);
            QVERIFY(writer.enqueue(invalid));
            bool completed = false, success = true;
            writer.afterDrained(failedTask.second, [&](bool ok) { completed = true; success = ok; });
            QTRY_VERIFY(completed);
            QVERIFY(!success); QVERIFY(writer.failed()); QCOMPARE(errors.count(), 1);
            QVERIFY(!writer.enqueue(measurement(failedTask.second)));
            QVERIFY(MeasureRecordRepo::findBySubTask(failedTask.second).isEmpty());
        }
    }
    void finishedWaitsForCommittedMeasurements() {
        const auto task = makeTask(1000); QVERIFY(!task.second.isEmpty());
        DeviceConnectionService conn; RelayTestCommandService cmd(&conn);
        PowerSupplyService power(0);
        RelayTestWorkflowService w(&conn, &cmd, {&power});
        RelayTestWorkflowService::ActiveTaskContext context;
        context.slot = 0; context.calibTaskId = task.first; context.subTaskId = task.second;
        context.profile.contactGroups = 1;
        RelayMetricRule rule; rule.itemBit = 0; rule.linkId = -1; rule.required = true;
        rule.name = QStringLiteral("线圈功率"); rule.unit = QStringLiteral("W");
        context.profile.metrics.append(rule); context.profile.requiredMetricMask = 1;
        w.m_activeTasks.insert(100, context); w.m_powerSlots.insert(0);
        w.ensureMeasurementWriter();
        for (int cycle = 1; cycle <= 1000; ++cycle)
            QVERIFY(w.m_measurementWriter->enqueue(measurement(task.second, cycle)));
        const auto otherTask = makeTask(1000, 1); QVERIFY(!otherTask.second.isEmpty());
        for (int cycle = 1; cycle <= 1000; ++cycle)
            QVERIFY(w.m_measurementWriter->enqueue(measurement(otherTask.second, cycle)));
        QSignalSpy finished(&w, &RelayTestWorkflowService::testFinished);
        BacpRelayTestCodec::TestFinished result;
        result.taskId = 100; result.result = 1; result.completedCycles = 1000;
        w.handleTestFinished(0, result);
        QCOMPARE(finished.count(), 0);
        QVERIFY(w.m_finishingTasks.contains(100));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
        QVERIFY(finished.first().at(1).toBool());
        QCOMPARE(MeasureRecordRepo::findBySubTask(task.second).size(), 1000);
        SubTask stored; QVERIFY(SubTaskRepo::findById(task.second, &stored));
        QCOMPARE(stored.result(), QStringLiteral("PASS"));
        QCOMPARE(stored.passCount(), 1000);
        QTRY_COMPARE_WITH_TIMEOUT(w.m_measurementWriter->pendingCount(), 0, 10000);
        QCOMPARE(MeasureRecordRepo::findBySubTask(otherTask.second).size(), 1000);
    }
    void eightSlotsThousandRoundsBatchQueue() {
        QStringList tasks;
        for (int slot = 0; slot < 8; ++slot) {
            const auto task = makeTask(1000, slot); QVERIFY(!task.second.isEmpty());
            tasks.append(task.second);
        }
        MeasurementWriter writer(Database::instance()->filePath());
        QSignalSpy errors(&writer, &MeasurementWriter::writeFailed);
        QElapsedTimer elapsed; elapsed.start();
        for (int cycle = 1; cycle <= 1000; ++cycle) {
            for (const auto &task : tasks) {
                for (int item = 0; item < 24; ++item) {
                    while (writer.pendingCount() >= 3000 && elapsed.elapsed() < 60000)
                        QTest::qWait(1);
                    QVERIFY(elapsed.elapsed() < 60000);
                    auto record = measurement(task, cycle); record.setValue(item);
                    QVERIFY(writer.enqueue(record));
                }
            }
        }
        writer.flush();
        QTRY_COMPARE_WITH_TIMEOUT(writer.pendingCount(), 0, 15000);
        QCOMPARE(errors.count(), 0);
        for (const auto &task : tasks) {
            const auto rows = MeasureRecordRepo::findBySubTask(task);
            QCOMPARE(rows.size(), 24000);
            QSet<qint64> ids;
            for (const auto &row : rows) ids.insert(row.id());
            QCOMPARE(ids.size(), 24000);
        }
        qInfo() << "8x1000x24 queued records elapsed_ms=" << elapsed.elapsed();
    }
    void pendingAbortProtectsPowerBeforeCommit() {
        const auto task = makeTask(); QVERIFY(!task.second.isEmpty());
        DeviceConnectionService conn; RelayTestCommandService cmd(&conn);
        PowerSupplyService power(0); RelayTestWorkflowService w(&conn, &cmd, {&power});
        RelayTestWorkflowService::ActiveTaskContext context;
        context.slot = 0; context.calibTaskId = task.first; context.subTaskId = task.second;
        w.m_activeTasks.insert(103, context); w.m_powerSlots.insert(0); w.ensureMeasurementWriter();
        QVERIFY(w.m_measurementWriter->enqueue(measurement(task.second)));
        QSignalSpy finished(&w, &RelayTestWorkflowService::testFinished);
        w.failSharedPower(QStringLiteral("injected power fault"));
        QCOMPARE(power.property("offs").toInt(), 1);
        QCOMPARE(finished.count(), 0);
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
        QVERIFY(!finished.first().at(1).toBool());
        QCOMPARE(MeasureRecordRepo::findBySubTask(task.second).size(), 1);
        SubTask stored; QVERIFY(SubTaskRepo::findById(task.second, &stored));
        QCOMPARE(stored.result(), QStringLiteral("ABORTED"));
    }
    void finalStateWriteFailureCannotPass() {
        const auto task = makeTask(); QVERIFY(!task.second.isEmpty());
        PowerSupplyService power(0); RelayTestWorkflowService w(nullptr, nullptr, {&power});
        RelayTestWorkflowService::ActiveTaskContext context;
        context.slot = 0; context.calibTaskId = task.first; context.subTaskId = task.second;
        w.m_activeTasks.insert(102, context); w.m_powerSlots.insert(0);
        Database::instance()->exec(QStringLiteral(
            "CREATE TRIGGER reject_final_state BEFORE UPDATE ON sub_task "
            "WHEN NEW.result='PASS' BEGIN SELECT RAISE(ABORT,'injected failure'); END"));
        QSignalSpy finished(&w, &RelayTestWorkflowService::testFinished);
        BacpRelayTestCodec::TestFinished result;
        result.taskId = 102; result.result = 1; result.completedCycles = 1;
        w.handleTestFinished(0, result);
        Database::instance()->exec(QStringLiteral("DROP TRIGGER reject_final_state"));
        QCOMPARE(finished.count(), 1);
        QVERIFY(!finished.first().at(1).toBool()); QVERIFY(w.m_storageFailed);
        SubTask stored; QVERIFY(SubTaskRepo::findById(task.second, &stored));
        QVERIFY(stored.result() != QStringLiteral("PASS"));
    }
    void writeFailureStopsPowerAndCannotPass() {
        const auto task = makeTask(); QVERIFY(!task.second.isEmpty());
        DeviceConnectionService conn; RelayTestCommandService cmd(&conn);
        PowerSupplyService power(0); RelayTestWorkflowService w(&conn, &cmd, {&power});
        RelayTestWorkflowService::ActiveTaskContext context;
        context.slot = 0; context.calibTaskId = task.first; context.subTaskId = task.second;
        w.m_activeTasks.insert(101, context); w.m_powerSlots.insert(0); w.ensureMeasurementWriter();
        auto invalid = measurement(task.second); invalid.setItemBit(99);
        QVERIFY(w.m_measurementWriter->enqueue(invalid));
        QSignalSpy finished(&w, &RelayTestWorkflowService::testFinished);
        w.m_measurementWriter->flush();
        QTRY_VERIFY(w.m_storageFailed);
        QTRY_COMPARE(finished.count(), 1);
        QVERIFY(!finished.first().at(1).toBool());
        QCOMPARE(power.property("offs").toInt(), 1);
        SubTask stored; QVERIFY(SubTaskRepo::findById(task.second, &stored));
        QCOMPARE(stored.result(), QStringLiteral("ABORTED"));
    }
    void sequenceEndReachesBothBoards() {
        DeviceConnectionService conn;
        QVERIFY(conn.startTcpServer(0));
        QTRY_VERIFY(conn.isListening());
        QTcpSocket first, second;
        first.connectToHost(QHostAddress::LocalHost, conn.listenPort());
        second.connectToHost(QHostAddress::LocalHost, conn.listenPort());
        QTRY_COMPARE(first.state(),QAbstractSocket::ConnectedState);
        QTRY_COMPARE(second.state(),QAbstractSocket::ConnectedState);
        first.write(BacpHeartbeatCodec::buildHeartbeatRequest(1,1));
        second.write(BacpHeartbeatCodec::buildHeartbeatRequest(1,2));
        QTRY_VERIFY(conn.isConnected(0) && conn.isConnected(1));
        RelayTestCommandService cmd(&conn);
        PowerSupplyService power(0);
        RelayTestWorkflowService w(&conn,&cmd,{&power}); seed(w);
        QSignalSpy sent(&conn,&DeviceConnectionService::rawDataSent);
        w.m_sweepReadySlots={0,1}; w.tryBeginSharedSweep();
        emit power.voltageReady(1,1);
        QTRY_COMPARE(power.property("prepares").toInt(),2);
        emit power.voltageReady(2,2);
        QTRY_COMPARE(power.property("prepares").toInt(),3);
        emit power.voltageReady(3,3);
        QTRY_COMPARE(sent.count(),2);
        QSet<int> receivedSlots;
        for (const auto &args : sent) {
            receivedSlots.insert(args[0].toInt());
            QCOMPARE(quint8(args[1].toByteArray().at(2)),quint8(0x27));
        }
        QCOMPARE(receivedSlots,QSet<int>({0,1}));
        QCOMPARE(power.property("offs").toInt(),0);
        BacpRelayTestCodec::TestFinished result;
        result.taskId=1; w.handleTestFinished(0,result);
        QCOMPARE(power.property("offs").toInt(),0);
        result.taskId=2; w.handleTestFinished(1,result);
        QCOMPARE(power.property("offs").toInt(),1);
        conn.stop();
    }
};
QTEST_GUILESS_MAIN(SharedPowerWorkflowTest)
#include "shared_power_test.moc"
