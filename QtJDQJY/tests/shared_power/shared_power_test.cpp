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
