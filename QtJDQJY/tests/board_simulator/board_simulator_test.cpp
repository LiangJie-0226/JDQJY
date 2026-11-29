/**
 * @file board_simulator_test.cpp
 * @brief 板卡模拟器与上位机真实服务的TCP回环闭环验证。
 *
 * 模拟板卡经真实TCP接入 DeviceConnectionService，上位机侧的命令服务、
 * 工作流服务和持久化全部使用产品代码；仅程控电源用替身代替（无串口）。
 * 执行计划由仓库自带的三个案例XML经真实解析器生成，与工作台下发的计划一致。
 */
#include <QtTest>
#include <QElapsedTimer>
#include <QDir>
#include <QTimer>
#include <QSqlQuery>
#include <QSqlError>
#include "persist/Database.h"
#include <QFile>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTextStream>

#include <functional>
#include <optional>
#include <memory>
#include "service/TaskRecoveryStore.h"

#include "board_simulator.h"
#include "comm/DeviceConnectionService.h"
#include "model/MeasureRecord.h"
#include "model/SubTask.h"
#include "model/RelayTemplate.h"
#include "persist/Repository/MeasureRecordRepo.h"
#include "persist/Repository/SubTaskRepo.h"
#include "persist/Repository/CalibTaskRepo.h"
#include "persist/Repository/TemplateRepo.h"
#include "persist/Schema.h"
#include "protocol/BacpHeartbeatCodec.h"
#include "protocol/BacpRelayTestCodec.h"
#include "service/PowerSupplyService.h"
#include "util/Settings.h"
#include "service/RelayTestCommandService.h"
#include "service/RelayTestProfileService.h"
#include "service/RelayTestWorkflowService.h"

#ifndef BOARD_SIM_REAL_POWER
// 用可控电源替身驱动“到压”事件；不连接真实串口，也不证明硬件到压性能。
PowerSupplyService::PowerSupplyService(int slot, QObject *parent)
    : QObject(parent)
    , m_slot(slot)
{
}
int PowerSupplyService::slot() const { return m_slot; }
void PowerSupplyService::reloadSettings() {}
bool PowerSupplyService::open() { return true; }
void PowerSupplyService::close() {}
bool PowerSupplyService::prepareVoltage(double target)
{
    setProperty("prepares", property("prepares").toInt() + 1);
    setProperty("target", target);
    return true;
}
void PowerSupplyService::cancelPreparation() {}
bool PowerSupplyService::disableOutput()
{
    setProperty("offs", property("offs").toInt() + 1);
    return true;
}
double PowerSupplyService::measuredVoltage() const { return 0; }
#endif

namespace {
constexpr int kRecordsPerCycle = 40;  ///< 额定/老化单轮指标数：NC 4 + 线圈 2 + 吸合 15 + NO 4 + 释放 15。
constexpr int kRecordsStepUp = 4;     ///< 步进模式指标数：吸合、释放、保持低值、保持高值。

/** @brief 保持事件循环运转直到条件成立或超时。 */
bool waitFor(const std::function<bool()> &condition, int timeoutMs = 8000)
{
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < timeoutMs)
        QTest::qWait(5);
    return condition();
}

/**
 * @brief 用产品代码从种子库解析真实配置。
 *
 * 阈值、规则主键（measure_record 外键的参照）和执行计划都与工作台实际下发的一致。
 */
bool resolveProfile(int caseId, int serialNumber, RelayTestProfile *profile, QString *error)
{
    static int templateId = -1;
    if (templateId < 0) {
        /* 选用 OMRON MY4N-02：种子中它的线圈阻抗、电压、接触电阻和时间指标参与判定。 */
        const QList<RelayTemplate *> relays = TemplateRepo::findAllEnabled();
        for (const RelayTemplate *relay : relays) {
            if (relay && relay->code() == QLatin1String("MY4N-02-DC24"))
                templateId = relay->id();
        }
        qDeleteAll(relays);
        if (templateId < 0) {
            if (error)
                *error = QStringLiteral("种子库中没有型号 MY4N-02-DC24");
            return false;
        }
    }
    RelayTestProfileService service;
    if (!service.resolve(templateId, caseId, profile, error))
        return false;
    profile->dutSerial = QStringLiteral("SIM-%1").arg(serialNumber, 3, 10, QLatin1Char('0'));
    return true;
}

/** @brief 额定（案例1）或老化（案例3）配置。 */
bool coilProfile(bool aging, int serialNumber, RelayTestProfile *profile, QString *error)
{
    return resolveProfile(aging ? 3 : 1, serialNumber, profile, error);
}

/** @brief 步进案例（案例2）：把扫描范围缩小到 10/11/12V 三点，便于测试快速走完。 */
bool voltageProfile(int serialNumber, RelayTestProfile *profile, QString *error)
{
    if (!resolveProfile(2, serialNumber, profile, error))
        return false;
    profile->caseRule.startVoltageMv = 10000;
    profile->caseRule.maxVoltageMv = 12000;
    profile->caseRule.stepVoltageMv = 1000;
    profile->caseRule.stableTimeMs = 20;
    return true;
}

struct StartedTask {
    int slot = -1;
    quint32 taskId = 0;
    quint8 mode = 0;
    QString calibTaskId;
    QString subTaskId;
};

StartedTask startedTask(const QSignalSpy &spy, int index)
{
    const QList<QVariant> args = spy.at(index);
    StartedTask task;
    task.slot = args.at(0).toInt();
    task.taskId = args.at(1).toUInt();
    task.mode = quint8(args.at(2).toUInt());
    task.calibTaskId = args.at(3).toString();
    task.subTaskId = args.at(4).toString();
    return task;
}

struct FinishedTask {
    int slot = -1;
    bool passed = false;
    int cycles = 0;
    quint16 failMask = 0;
};

std::optional<FinishedTask> finishedForSlot(const QSignalSpy &spy, int slot)
{
    for (int index = 0; index < spy.count(); ++index) {
        const QList<QVariant> args = spy.at(index);
        if (args.at(0).toInt() != slot)
            continue;
        FinishedTask task;
        task.slot = slot;
        task.passed = args.at(1).toBool();
        task.cycles = args.at(2).toInt();
        task.failMask = quint16(args.at(3).toUInt());
        return task;
    }
    return std::nullopt;
}

/** @brief 一个用例专属的上位机服务集合与模拟板卡集合。 */
struct Harness {
    DeviceConnectionService connection;
    RelayTestCommandService commands{&connection};
    PowerSupplyService power{0};
    RelayTestWorkflowService workflow{&connection, &commands, {&power}};
    QSignalSpy started{&workflow, &RelayTestWorkflowService::testStarted};
    QSignalSpy startFailed{&workflow, &RelayTestWorkflowService::testStartFailed};
    QSignalSpy finished{&workflow, &RelayTestWorkflowService::testFinished};
    QSignalSpy powerRequests{&workflow, &RelayTestWorkflowService::powerAppliedRequired};
    QList<SimBoard *> boards;
    std::function<void(SimBoardOptions &, int boardId)> configure;

    Harness() {
#ifdef BOARD_SIM_REAL_POWER
        QObject::connect(&power, &PowerSupplyService::preparationStarted, &power, [this](double target) {
            power.setProperty("prepares", prepares() + 1); power.setProperty("target", target);
        });
        QObject::connect(&power, &PowerSupplyService::logGenerated, &power, [this](const QString &message) {
            if (message.contains(QStringLiteral("| OUTP 0"))) power.setProperty("offs", outputOffs() + 1);
        });
#endif
    }
    ~Harness() { qDeleteAll(boards); }

    /** @brief 启动上位机监听并让指定编号的板卡接入，等待全部槽位上线。 */
    bool start(const QList<int> &boardIds)
    {
        if (!connection.startTcpServer(0) || !waitFor([&] { return connection.isListening(); }, 3000))
            return false;
        for (int id : boardIds) {
            SimBoardOptions options;
            options.boardId = id;
            options.port = connection.listenPort();
            options.heartbeatMs = 200;
            options.reconnectMs = 100;
            options.stepDelayMs = 2;
            options.phaseDelayMs = 1;
            options.cycleDelayCapMs = 5;
            options.sweepTimeoutMs = 10000;
            if (configure)
                configure(options, id);
            boards.append(new SimBoard(options));
        }
        for (SimBoard *board : boards)
            board->open();
        const bool online = waitFor([&] {
            for (const SimBoard *board : boards) {
                if (!connection.isConnected(board->slot()))
                    return false;
            }
            return true;
        }, 5000);
        return online;
    }

    /** @brief 逐次回应上位机的设压请求，直到指定数量的任务走到终点。 */
    bool answerVoltageRequests(int expectedFinished, int timeoutMs = 20000)
    {
#ifdef BOARD_SIM_REAL_POWER
        return waitFor([&] { return finished.count() >= expectedFinished; }, timeoutMs);
#endif
        QElapsedTimer timer;
        timer.start();
        int answered = 0;
        while (finished.count() < expectedFinished && timer.elapsed() < timeoutMs) {
            QTest::qWait(5);
            const int prepares = power.property("prepares").toInt();
            if (prepares > answered) {
                const double target = power.property("target").toDouble();
                power.voltageReady(target, target);
                ++answered;
            }
        }
        return finished.count() >= expectedFinished;
    }

    int prepares() const { return power.property("prepares").toInt(); }
    int outputOffs() const { return power.property("offs").toInt(); }
};
} // namespace

class BoardSimulatorTest : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;

private slots:
    void initTestCase();
    void recoveryRejectsWrongIdentityAndIdleBoard();
    void restartHostReattachesRunningTask();
    void framesInteropWithHostCodecs();
    void heartbeatsClaimSlots();
    void ratedBatchStoresMetricsAndPasses();
    void agingBatchJudgesFailedMetrics();
    void repeatUsesOriginalReportAndCorrectRounds();
    void stepUpSweepPublishesVoltages();
    void stopAndDisconnectAbortTheGroup();
    void amcNotReadyTriggersHostRetry();
    void powerHandshakeRoundTrip();
    void validationFailureRejectsStart();
    void executableDrivesRatedBatch();
    void executableEightSlotsThousandRoundsTwice();
    void executableFaultCommandUsesDefaultCode();
};

void BoardSimulatorTest::initTestCase()
{
    QVERIFY(m_dir.isValid());
#ifdef BOARD_SIM_REAL_POWER
    Settings::instance()->setValue("power_supply/simulationEnabled", true);
    Settings::instance()->setValue("power_supply/simulationScenario", QStringLiteral("正常"));
    Settings::instance()->setValue("power_supply/simulationRiseMs", 40);
    Settings::instance()->setValue("power_supply/pollIntervalMs", 50);
    Settings::instance()->setValue("power_supply/stableSamples", 2);
    Settings::instance()->setValue("power_supply/readyTimeoutMs", 1000);
#endif
    QString error;
    QVERIFY2(Schema::ensureInitialized(m_dir.filePath("sim.db"), &error), qPrintable(error));
}

void BoardSimulatorTest::recoveryRejectsWrongIdentityAndIdleBoard()
{
    RelayTestProfile profile; QString error;
    QVERIFY2(coilProfile(true,900,&profile,&error),qPrintable(error));
    // 先通过真实启动建立冻结快照，再销毁编排器，模拟重启。
    Harness first; QVERIFY(first.start({1}));
    profile.caseRule.cycleCount=1;
    QVERIFY(first.workflow.startTest(0,profile));
    // 尚未下发START时也有快照；板卡空闲时绝不能重发开始。
    auto q=Database::instance()->exec("SELECT sub_task_id,protocol_task_id FROM sub_task WHERE result='PENDING' AND slot=0 ORDER BY created_at DESC LIMIT 1");
    QVERIFY(q.next()); const auto id=q.value(0).toString(); const auto taskId=q.value(1).toUInt(); q.finish();
    RecoverableTask recovered;
    QVERIFY(!TaskRecoveryStore::load(1,taskId,&recovered,&error));
    QVERIFY(!TaskRecoveryStore::load(0,taskId+1,&recovered,&error));
    QVERIFY(TaskRecoveryStore::load(0,taskId,&recovered,&error));
    QCOMPARE(recovered.profile.dutSerial,profile.dutSerial);
    PowerSupplyService power(0); DeviceConnectionService connection; RelayTestCommandService command(&connection);
    RelayTestWorkflowService workflow(&connection,&command,{&power});
    QSignalSpy restored(&workflow,&RelayTestWorkflowService::testRestored);
    BacpRelayTestCodec::StateChanged wrong; wrong.taskId=taskId+1; wrong.state=6;
    command.stateChangedReceived(0,wrong); QCOMPARE(restored.count(),0);
    auto corrupt=Database::instance()->prepare("UPDATE task_execution_snapshot SET profile=? WHERE sub_task_id=?");
    corrupt.addBindValue(QByteArray("corrupt")); corrupt.addBindValue(id); QVERIFY(corrupt.exec());
    QVERIFY(!TaskRecoveryStore::load(0,taskId,&recovered,&error));
    BacpRelayTestCodec::StateChanged idle; command.stateChangedReceived(0,idle);
    SubTask task; QVERIFY(SubTaskRepo::findById(id,&task)); QCOMPARE(task.result(),QStringLiteral("ABORTED"));
    QCOMPARE(restored.count(),0); QCOMPARE(power.property("prepares").toInt(),0);
    QVERIFY(TaskRecoveryStore::save(id,profile)==false); // 已有快照不得被悄悄覆盖。
}

void BoardSimulatorTest::restartHostReattachesRunningTask()
{
    PowerSupplyService power(0);
    auto connection=std::make_unique<DeviceConnectionService>();
    auto command=std::make_unique<RelayTestCommandService>(connection.get());
    auto workflow=std::make_unique<RelayTestWorkflowService>(connection.get(),command.get(),QList<PowerSupplyService*>{&power});
    QVERIFY(connection->startTcpServer(0)); QVERIFY(waitFor([&]{return connection->isListening();}));
    const auto port=connection->listenPort();
    SimBoardOptions options; options.port=port; options.heartbeatMs=50; options.reconnectMs=50;
    options.stepDelayMs=2; options.phaseDelayMs=1; options.cycleDelayCapMs=100;
    options.continueOnHostDisconnect=true;
    SimBoard board(options); board.open(); QVERIFY(waitFor([&]{return connection->isConnected(0);}));
    RelayTestProfile profile; QString error; QVERIFY2(coilProfile(true,901,&profile,&error),qPrintable(error));
    profile.caseRule.cycleCount=20;
    QSignalSpy started(workflow.get(),&RelayTestWorkflowService::testStarted);
    QVERIFY(workflow->startTest(0,profile)); power.voltageReady(24,24);
    QVERIFY(waitFor([&]{return started.count()==1;})); const auto original=startedTask(started,0);
    QVERIFY(waitFor([&]{return board.completedCycles()>=3;}));
    workflow.reset(); command.reset(); connection.reset();
    SubTask unsubmitted; unsubmitted.setCalibTaskId(original.calibTaskId);
    unsubmitted.setRelaySn(QStringLiteral("NOT-SENT")); unsubmitted.setSlot(7);
    const auto unsubmittedId=SubTaskRepo::insert(&unsubmitted); QVERIFY(!unsubmittedId.isEmpty());
    Database::instance()->close();
    QVERIFY2(Schema::ensureInitialized(m_dir.filePath("sim.db"), &error), qPrintable(error));
    // 执行生产 main() 同一步骤，防止启动清理提前破坏接管记录。
    QVERIFY(CalibTaskRepo::recoverInterruptedTasks());
    SubTask preserved; QVERIFY(SubTaskRepo::findById(original.subTaskId,&preserved));
    QCOMPARE(preserved.result(),QStringLiteral("PENDING"));
    QVERIFY(SubTaskRepo::findById(unsubmittedId,&unsubmitted));
    QCOMPARE(unsubmitted.result(),QStringLiteral("ABORTED"));
    QVERIFY(CalibTaskRepo::recoverInterruptedTasks()); // 启动恢复应可重复执行。
    QVERIFY(SubTaskRepo::findById(original.subTaskId,&preserved));
    QCOMPARE(preserved.result(),QStringLiteral("PENDING"));
    // 原数据库和板卡保留，重建全部上位机协议及编排对象，并重新建立TCP连接。
    connection=std::make_unique<DeviceConnectionService>();
    command=std::make_unique<RelayTestCommandService>(connection.get());
    workflow=std::make_unique<RelayTestWorkflowService>(connection.get(),command.get(),QList<PowerSupplyService*>{&power});
    QSignalSpy restored(workflow.get(),&RelayTestWorkflowService::testRestored);
    QSignalSpy restarted(workflow.get(),&RelayTestWorkflowService::testStarted);
    QSignalSpy finished(workflow.get(),&RelayTestWorkflowService::testFinished);
    QVERIFY(connection->startTcpServer(port));
    QVERIFY(waitFor([&]{return restored.count()==1;}));
    QCOMPARE(restored.first().at(1).toUInt(),original.taskId);
    QCOMPARE(restored.first().at(2).toString(),original.calibTaskId);
    QCOMPARE(restored.first().at(3).toString(),original.subTaskId);
    QCOMPARE(restarted.count(),0);
    RelayTestProfile frozen; QVERIFY(TaskRecoveryStore::loadProfile(original.subTaskId,&frozen));
    QCOMPARE(frozen.dutSerial,profile.dutSerial); QCOMPARE(frozen.caseRule.cycleCount,quint16(20));
    QVERIFY(waitFor([&]{return finished.count()==1;},15000));
    QCOMPARE(finished.first().at(2).toInt(),20);
    auto records=MeasureRecordRepo::findBySubTask(original.subTaskId);
    QVERIFY(records.size()<=20*kRecordsPerCycle); QVERIFY(records.size()>0);
    QSet<QString> recordKeys;
    for (const auto &record:records) {
        const auto key=QStringLiteral("%1:%2:%3").arg(record.cycleNo()).arg(record.itemBit()).arg(record.channel());
        QVERIFY(!recordKeys.contains(key)); recordKeys.insert(key);
    }
    SubTask task; QVERIFY(SubTaskRepo::findById(original.subTaskId,&task));
    QCOMPARE(task.protocolTaskId(),original.taskId);
    QCOMPARE(task.cycleCount(),20);
    const auto sourceResult=task.result();
    if(records.size()<20*kRecordsPerCycle) QVERIFY(!finished.first().at(1).toBool());
    // 从报告冻结参数再次执行，必须生成新任务，原记录不变。
    QVERIFY(workflow->startTest(0,frozen)); power.voltageReady(24,24);
    QVERIFY(waitFor([&]{return restarted.count()==1;}));
    const auto retry=startedTask(restarted,0);
    QVERIFY(retry.subTaskId!=original.subTaskId); QVERIFY(retry.calibTaskId!=original.calibTaskId);
    QVERIFY(retry.taskId!=original.taskId);
    QVERIFY(waitFor([&]{return finished.count()==2;},15000));
    QCOMPARE(MeasureRecordRepo::findBySubTask(original.subTaskId).size(),records.size());
    QVERIFY(SubTaskRepo::findById(original.subTaskId,&task)); QCOMPARE(task.result(),sourceResult);
    workflow.reset(); command.reset(); connection.reset(); board.close();
}

void BoardSimulatorTest::framesInteropWithHostCodecs()
{
    /* 模拟器编码的综合校验应答必须能被上位机解码器按字段还原。 */
    bacp::Frame validateAck;
    validateAck.command = bacp::ValidateConfigAck;
    validateAck.flags = bacp::IsAck;
    validateAck.sequence = 0x5AU;
    validateAck.param[0] = 2U;
    validateAck.payload = bacp::PayloadWriter()
                              .u32(0x11223344U)
                              .u32(0xAABBCCDDU)
                              .u8(0U)
                              .u8(2U)
                              .u16(0U)
                              .u32(0U)
                              .toByteArray();
    bacp::Frame metric;
    metric.command = bacp::MetricResult;
    metric.sequence = 3U;
    metric.param[0] = 2U;
    metric.payload = bacp::PayloadWriter()
                         .u32(0x11223344U)
                         .u16(7U)
                         .u8(0U)
                         .u8(5U)
                         .u8(3U)
                         .u8(3U)
                         .u8(1U)
                         .u8(0U)
                         .i32(-42)
                         .u32(1234U)
                         .u32(0U)
                         .toByteArray();

    BacpRelayTestCodec hostCodec;
    const BacpRelayTestCodec::DecodedFrames decoded =
        hostCodec.process(bacp::pack(validateAck) + bacp::pack(metric));
    QCOMPARE(decoded.validationAcks.size(), 1);
    QCOMPARE(decoded.validationAcks.first().taskId, quint32(0x11223344U));
    QCOMPARE(decoded.validationAcks.first().configCrc32, quint32(0xAABBCCDDU));
    QCOMPARE(decoded.validationAcks.first().sequence, quint8(0x5AU));
    QVERIFY(decoded.validationAcks.first().accepted());
    QCOMPARE(decoded.metricResults.size(), 1);
    QCOMPARE(decoded.metricResults.first().cycleIndex, quint16(7U));
    QCOMPARE(decoded.metricResults.first().itemBit, quint8(5U));
    QCOMPARE(decoded.metricResults.first().channel, quint8(3U));
    QCOMPARE(decoded.metricResults.first().value, qint32(-42));

    /* 上位机编码的开始命令：帧前有垃圾且被拆成两段，模拟器仍应完整还原。 */
    const QByteArray startFrame = BacpRelayTestCodec::buildStartTest(77U, 2U, 0x12345678U, 9U);
    bacp::FrameAssembler assembler;
    assembler.feed(QByteArrayLiteral("junk") + startFrame.first(5));
    QCOMPARE(assembler.takeFrames().size(), 0);
    assembler.feed(startFrame.sliced(5));
    QList<bacp::Frame> frames = assembler.takeFrames();
    QCOMPARE(frames.size(), 1);
    QCOMPARE(frames.first().command, bacp::StartTest);
    QCOMPARE(frames.first().sequence, quint8(9U));
    QCOMPARE(frames.first().param[0], quint8(2U));
    const bacp::PayloadReader payload(frames.first().payload);
    QCOMPARE(payload.u32(0), quint32(77U));
    QCOMPARE(payload.u32(4), quint32(0x12345678U));

    /* CRC错误的帧被丢弃，紧随其后的合法心跳仍能恢复。 */
    QByteArray corrupted = BacpHeartbeatCodec::buildHeartbeatRequest(3U, 2U);
    corrupted[corrupted.size() - 2] =
        char(quint8(corrupted.at(corrupted.size() - 2)) ^ 0xFFU);
    assembler.feed(corrupted + BacpHeartbeatCodec::buildHeartbeatRequest(4U, 3U));
    frames = assembler.takeFrames();
    QCOMPARE(frames.size(), 1);
    QCOMPARE(frames.first().command, bacp::Heartbeat);
    QCOMPARE(frames.first().param[0], quint8(3));
    QCOMPARE(assembler.crcErrors(), 1U);
}

void BoardSimulatorTest::heartbeatsClaimSlots()
{
    Harness sparse;
    QVERIFY(sparse.start({1, 3}));
    QCOMPARE(sparse.boards.size(), 2);
    QVERIFY(sparse.connection.isConnected(0));
    QVERIFY(!sparse.connection.isConnected(1));
    QVERIFY(sparse.connection.isConnected(2));

    /* 八块板卡同时接入时，八个槽位都应被上位机识别。 */
    Harness full;
    QVERIFY(full.start({1, 2, 3, 4, 5, 6, 7, 8}));
    QCOMPARE(full.boards.size(), 8);
    for (int slot = 0; slot < 8; ++slot) {
        QVERIFY2(full.connection.isConnected(slot),
                 qPrintable(QStringLiteral("槽位 %1 未上线").arg(slot)));
    }

    /* 断线重连后凭同一板卡ID重新认槽。 */
    full.boards.last()->dropLink();
    QVERIFY(waitFor([&] { return !full.connection.isConnected(7); }, 3000));
    QVERIFY(waitFor([&] { return full.connection.isConnected(7); }, 5000));
}

void BoardSimulatorTest::ratedBatchStoresMetricsAndPasses()
{
    Harness h;
    QVERIFY(h.start({1, 2}));
    /* 2号板卡逐小片发送，验证上位机对拆包的流式解析。 */
    h.boards.at(1)->setFragmented(true);

    RelayTestProfile first;
    RelayTestProfile second;
    QString error;
    QVERIFY2(coilProfile(false, 1, &first, &error), qPrintable(error));
    QVERIFY2(coilProfile(false, 2, &second, &error), qPrintable(error));
    QVERIFY(h.workflow.startBatch({0, 1}, {first, second}));
    QVERIFY(h.answerVoltageRequests(2));

    QCOMPARE(h.startFailed.count(), 0);
    QCOMPARE(h.started.count(), 2);
    QCOMPARE(h.finished.count(), 2);
    QCOMPARE(h.powerRequests.count(), 0);
    QCOMPARE(h.prepares(), 1);
    for (int index = 0; index < 2; ++index) {
        const StartedTask task = startedTask(h.started, index);
        QCOMPARE(task.mode, quint8(2));
        QCOMPARE(MeasureRecordRepo::findBySubTask(task.subTaskId).size(), kRecordsPerCycle);
        SubTaskHistoryRow row;
        QVERIFY(SubTaskRepo::findHistoryById(task.subTaskId, &row));
        QCOMPARE(row.result, QStringLiteral("PASS"));
        QCOMPARE(row.completedCycleCount, 1);
        const FinishedTask result = *finishedForSlot(h.finished, task.slot);
        QVERIFY(result.passed);
        QCOMPARE(result.cycles, 1);
        QCOMPARE(result.failMask, quint16(0));
        QCOMPARE(h.boards.at(index)->metricsSent(), quint32(kRecordsPerCycle));
    }
    QCOMPARE(h.outputOffs(), 1);
}
void BoardSimulatorTest::agingBatchJudgesFailedMetrics()
{
    Harness h;
    /* 计划写的是10轮，这里只跑3轮，验证上位机按实际完成轮次判定。 */
    h.configure = [](SimBoardOptions &options, int) { options.cycleCountOverride = 3; };
    QVERIFY(h.start({1, 2, 3}));
    h.boards.at(0)->setMetricOutcome({1}, {});  /* 线圈阻抗超限 */
    h.boards.at(1)->setMetricOutcome({}, {5});  /* 接触电阻无有效采样 */

    RelayTestProfile profiles[3];
    QString error;
    for (int index = 0; index < 3; ++index) {
        QVERIFY2(coilProfile(true, index + 1, &profiles[index], &error), qPrintable(error));
    }
    QVERIFY(h.workflow.startBatch({0, 1, 2}, {profiles[0], profiles[1], profiles[2]}));
    QVERIFY(h.answerVoltageRequests(3));

    QCOMPARE(h.startFailed.count(), 0);
    QCOMPARE(h.finished.count(), 3);
    const std::optional<FinishedTask> overLimit = finishedForSlot(h.finished, 0);
    const std::optional<FinishedTask> invalid = finishedForSlot(h.finished, 1);
    const std::optional<FinishedTask> sound = finishedForSlot(h.finished, 2);
    QVERIFY(overLimit.has_value());
    QVERIFY(invalid.has_value());
    QVERIFY(sound.has_value());
    QVERIFY(!overLimit->passed);
    QCOMPARE(overLimit->cycles, 3);
    QCOMPARE(overLimit->failMask, quint16(0x0002));
    QVERIFY(!invalid->passed);
    QCOMPARE(invalid->failMask, quint16(0x0020));
    QVERIFY(sound->passed);
    QCOMPARE(sound->failMask, quint16(0));

    const char *const expectedResults[3] = {"FAIL", "FAIL", "PASS"};
    for (int index = 0; index < 3; ++index) {
        const StartedTask task = startedTask(h.started, index);
        QCOMPARE(task.mode, quint8(3));
        QCOMPARE(MeasureRecordRepo::findBySubTask(task.subTaskId).size(),
                 3 * kRecordsPerCycle);
        SubTaskHistoryRow row;
        QVERIFY(SubTaskRepo::findHistoryById(task.subTaskId, &row));
        QCOMPARE(row.result, QString::fromLatin1(expectedResults[task.slot]));
        QCOMPARE(row.completedCycleCount, 3);
    }
    QCOMPARE(h.outputOffs(), 1);
}

void BoardSimulatorTest::repeatUsesOriginalReportAndCorrectRounds()
{
    for (int scenario = 0; scenario < 3; ++scenario) {
        const bool aging = scenario == 0;
        const bool stepUp = scenario == 2;
        Harness h;
        h.configure = [](SimBoardOptions &options, int) { options.cycleCountOverride = 3; };
        QVERIFY(h.start({1}));
        RelayTestProfile profile;
        QString error;
        const bool resolved = stepUp ? voltageProfile(801, &profile, &error)
                                     : coilProfile(aging, 801, &profile, &error);
        QVERIFY2(resolved, qPrintable(error));
        if (aging)
            profile.caseRule.cycleCount = 6;

        QVERIFY(h.workflow.startBatch({0}, {profile}));
        QVERIFY(h.answerVoltageRequests(1));
        const auto first = startedTask(h.started, 0);
        const auto originalRows = MeasureRecordRepo::findBySubTask(first.subTaskId);
        QVERIFY(!originalRows.isEmpty());

        QVERIFY(h.workflow.startBatch({0}, {profile}, {{0, first.subTaskId}}));
        QVERIFY(h.answerVoltageRequests(2));
        const auto repeated = startedTask(h.started, 1);
        QCOMPARE(repeated.subTaskId, first.subTaskId);
        QCOMPARE(repeated.calibTaskId, first.calibTaskId);
        const auto rows = MeasureRecordRepo::findBySubTask(first.subTaskId);
        QCOMPARE(rows.size(), aging ? 6 * kRecordsPerCycle : stepUp ? kRecordsStepUp : kRecordsPerCycle);
        QSet<qint64> originalIds;
        for (const auto &row : originalRows)
            originalIds.insert(row.id());
        QSet<QString> identities;
        for (const auto &row : rows) {
            const auto key = QStringLiteral("%1/%2/%3").arg(row.cycleNo()).arg(row.itemBit()).arg(row.channel());
            QVERIFY(!identities.contains(key));
            identities.insert(key);
            QCOMPARE(originalIds.contains(row.id()), aging && row.cycleNo() <= 3);
        }
        SubTask stored;
        QVERIFY(SubTaskRepo::findById(first.subTaskId, &stored));
        QCOMPARE(stored.cycleCount(), aging ? 6 : 1);
        QCOMPARE(stored.result(), QStringLiteral("PASS"));
    }
}

void BoardSimulatorTest::stepUpSweepPublishesVoltages()
{
    Harness h;
    QVERIFY(h.start({1, 2}));
    RelayTestProfile profiles[2];
    QString error;
    for (int index = 0; index < 2; ++index) {
        QVERIFY2(voltageProfile(index + 1, &profiles[index], &error), qPrintable(error));
    }
    QVERIFY(h.workflow.startBatch({0, 1}, {profiles[0], profiles[1]}));
    /* 预置电压后上位机逐点扫描 10/11/12V，每个点都由本测试回应“到压”。 */
    QVERIFY(h.answerVoltageRequests(2));

    QCOMPARE(h.startFailed.count(), 0);
    QCOMPARE(h.finished.count(), 2);
    QCOMPARE(h.prepares(), 4);
    for (int index = 0; index < 2; ++index) {
        const StartedTask task = startedTask(h.started, index);
        QCOMPARE(task.mode, quint8(1));
        QCOMPARE(MeasureRecordRepo::findBySubTask(task.subTaskId).size(), kRecordsStepUp);
        SubTaskHistoryRow row;
        QVERIFY(SubTaskRepo::findHistoryById(task.subTaskId, &row));
        QCOMPARE(row.result, QStringLiteral("PASS"));
        QCOMPARE(h.boards.at(index)->metricsSent(), quint32(kRecordsStepUp));
        const std::optional<FinishedTask> result = finishedForSlot(h.finished, task.slot);
        QVERIFY(result.has_value());
        QVERIFY(result->passed);
    }
    QCOMPARE(h.outputOffs(), 1);
}

void BoardSimulatorTest::stopAndDisconnectAbortTheGroup()
{
    Harness h;
    h.configure = [](SimBoardOptions &options, int) { options.cycleCountOverride = 200; };
    QVERIFY(h.start({1, 2}));
    RelayTestProfile profiles[2];
    QString error;
    for (int index = 0; index < 2; ++index) {
        QVERIFY2(coilProfile(true, index + 1, &profiles[index], &error), qPrintable(error));
    }
    QVERIFY(h.workflow.startBatch({0, 1}, {profiles[0], profiles[1]}));
    QVERIFY(waitFor([&] { return h.prepares() >= 1; }));
    const double initial = h.power.property("target").toDouble();
    h.power.voltageReady(initial, initial);
    QVERIFY(waitFor([&] { return h.started.count() == 2; }));

    /* 1) 上位机停止单槽：该槽以“停止”收尾，另一槽仍在运行，公共输出保持。 */
    QVERIFY(h.workflow.stopTest(0));
    QVERIFY(waitFor([&] { return finishedForSlot(h.finished, 0).has_value(); }));
    QVERIFY(!finishedForSlot(h.finished, 0)->passed);
    QCOMPARE(h.outputOffs(), 0);

    /* 2) 运行中断开另一块板卡：上位机按整组失联处理并关断公共输出。 */
    h.boards.at(1)->dropLink();
    QVERIFY(waitFor([&] { return finishedForSlot(h.finished, 1).has_value(); }));
    QVERIFY(!finishedForSlot(h.finished, 1)->passed);
    QCOMPARE(h.outputOffs(), 1);
    QCOMPARE(h.finished.count(), 2);

    /* 3) 板卡自动重连后重新认槽；上位机的状态查询得到明确空闲快照，不会重复收尾。 */
    QVERIFY(waitFor([&] { return h.connection.isConnected(1); }, 5000));
    QVERIFY(waitFor([&] { return h.boards.at(1)->phase() == SimBoard::Phase::Idle; }));
    QTest::qWait(300);
    QCOMPARE(h.finished.count(), 2);
}
void BoardSimulatorTest::amcNotReadyTriggersHostRetry()
{
    Harness h;
    /* 1号板卡前两次综合校验返回“AMC快照未就绪”，上位机应在总超时内自动重试。 */
    h.configure = [](SimBoardOptions &options, int boardId) {
        if (boardId == 1)
            options.amcNotReadyTimes = 2;
    };
    QVERIFY(h.start({1}));
    RelayTestProfile profile;
    QString error;
    QVERIFY2(coilProfile(false, 1, &profile, &error), qPrintable(error));
    QVERIFY(h.workflow.startBatch({0}, {profile}));
    QVERIFY(h.answerVoltageRequests(1));

    QCOMPARE(h.startFailed.count(), 0);
    QCOMPARE(h.finished.count(), 1);
    QVERIFY(finishedForSlot(h.finished, 0)->passed);
    QVERIFY(h.boards.first()->validateRequestCount() >= 3);
}

void BoardSimulatorTest::powerHandshakeRoundTrip()
{
    Harness h;
    /* 当前固件未启用运行期电源请求；这里让两块板卡在设压步骤主动请求，覆盖上位机握手分支。 */
    h.configure = [](SimBoardOptions &options, int) { options.powerHandshake = true; };
    QVERIFY(h.start({1, 2}));
    RelayTestProfile profiles[2];
    QString error;
    for (int index = 0; index < 2; ++index) {
        QVERIFY2(coilProfile(false, index + 1, &profiles[index], &error), qPrintable(error));
    }
    QVERIFY(h.workflow.startBatch({0, 1}, {profiles[0], profiles[1]}));
    QVERIFY(h.answerVoltageRequests(2));

    QCOMPARE(h.startFailed.count(), 0);
    QCOMPARE(h.finished.count(), 2);
    QCOMPARE(h.powerRequests.count(), 2);
    /* 一次启动前预置 + 一次运行期调压。 */
    QCOMPARE(h.prepares(), 2);
    for (int slot = 0; slot < 2; ++slot) {
        const std::optional<FinishedTask> result = finishedForSlot(h.finished, slot);
        QVERIFY(result.has_value());
        QVERIFY(result->passed);
    }
    QCOMPARE(h.outputOffs(), 1);
}

void BoardSimulatorTest::validationFailureRejectsStart()
{
    Harness h;
    /* 综合校验固定返回“输出不安全”(7)：上位机应中止启动链并关断公共输出。 */
    h.configure = [](SimBoardOptions &options, int) { options.validateErrorCode = 7; };
    QVERIFY(h.start({1}));
    RelayTestProfile profile;
    QString error;
    QVERIFY2(coilProfile(false, 1, &profile, &error), qPrintable(error));
    QVERIFY(h.workflow.startBatch({0}, {profile}));
    QVERIFY(waitFor([&] { return h.prepares() >= 1; }));
    const double initial = h.power.property("target").toDouble();
    h.power.voltageReady(initial, initial);

    QVERIFY(waitFor([&] { return h.startFailed.count() == 1; }));
    QCOMPARE(h.started.count(), 0);
    QCOMPARE(h.finished.count(), 0);
    QCOMPARE(h.outputOffs(), 1);
}

void BoardSimulatorTest::executableDrivesRatedBatch()
{
    /*
     * 直接运行交付的 BoardSimulator 可执行文件：验证跨进程真实TCP、
     * 命令行参数解析和控制台命令通道。需要先用 build-board-simulator.ps1 构建模拟器。
     */
    const QString executable = QCoreApplication::applicationDirPath()
                               + QStringLiteral("/BoardSimulator")
#ifdef Q_OS_WIN
                               + QStringLiteral(".exe")
#endif
        ;
    if (!QFile::exists(executable))
        QSKIP("BoardSimulator.exe 不存在，请先运行 tools/build-board-simulator.ps1");

    Harness h;
    QVERIFY(h.connection.startTcpServer(0));
    QVERIFY(waitFor([&] { return h.connection.isListening(); }, 3000));

    QProcess simulator;
    simulator.setProcessChannelMode(QProcess::MergedChannels);
    QByteArray output;
    const auto drain = [&simulator, &output] { output += simulator.readAllStandardOutput(); };
    const auto outputText = [&output] {
        return output.size() > 4000 ? output.last(4000) : output;
    };
    simulator.start(executable,
                    {QStringLiteral("--port"),
                     QString::number(h.connection.listenPort()),
                     QStringLiteral("--boards"), QStringLiteral("2"),
                     QStringLiteral("--heartbeat"), QStringLiteral("200"),
                     QStringLiteral("--step-ms"), QStringLiteral("5")});
    QVERIFY2(simulator.waitForStarted(5000), qPrintable(simulator.errorString()));
    QVERIFY2(waitFor([&] {
        drain();
        return h.connection.isConnected(0) && h.connection.isConnected(1);
    }, 15000), outputText().constData());

    RelayTestProfile profiles[2];
    QString error;
    for (int index = 0; index < 2; ++index) {
        QVERIFY2(coilProfile(false, index + 1, &profiles[index], &error), qPrintable(error));
    }
    QVERIFY(h.workflow.startBatch({0, 1}, {profiles[0], profiles[1]}));
    QVERIFY2(h.answerVoltageRequests(2, 30000), "batch did not finish");
    drain();
    QCOMPARE(h.startFailed.count(), 0);
    for (int slot = 0; slot < 2; ++slot) {
        const std::optional<FinishedTask> result = finishedForSlot(h.finished, slot);
        QVERIFY(result.has_value());
        QVERIFY(result->passed);
    }

    /* 控制台命令通道：status 打印两块板卡状态；quit 让进程正常退出。 */
    simulator.write("status\n");
    QVERIFY2(waitFor([&] {
        drain();
        return output.contains("link=connected task=0");
    }, 5000), outputText().constData());
    simulator.write("quit\n");
    QVERIFY(simulator.waitForFinished(5000));
    drain();
    QCOMPARE(simulator.exitStatus(), QProcess::NormalExit);
    QCOMPARE(simulator.exitCode(), 0);
    /* 设置 BOARD_SIM_SHOW_OUTPUT=1 可转储模拟器的完整控制台输出，便于人工核对日志格式。 */
    if (qEnvironmentVariableIntValue("BOARD_SIM_SHOW_OUTPUT") != 0) {
        QTextStream err(stderr);
        err << Qt::endl << QString::fromUtf8(output) << Qt::endl;
    }
}
void BoardSimulatorTest::executableFaultCommandUsesDefaultCode()
{
    Harness h;
    QVERIFY(h.connection.startTcpServer(0));
    QVERIFY(waitFor([&] { return h.connection.isListening(); }, 3000));
    QProcess simulator; simulator.setProcessChannelMode(QProcess::MergedChannels);
    QByteArray output;
    connect(&simulator, &QProcess::readyReadStandardOutput, &simulator, [&] {
        output += simulator.readAllStandardOutput();
    });
    struct Cleanup { QProcess &process; ~Cleanup() {
        if (process.state() == QProcess::NotRunning) return;
        process.write("quit\n");
        if (!process.waitForFinished(3000)) { process.kill(); process.waitForFinished(3000); }
    }} cleanup{simulator};
    simulator.start(QCoreApplication::applicationDirPath() + QStringLiteral("/BoardSimulator.exe"),
        {"--port", QString::number(h.connection.listenPort()), "--boards", "1",
         "--step-ms", "10", "--cycles", "1000", "--cycle-delay", "10"});
    QVERIFY(simulator.waitForStarted(5000));
    QVERIFY(waitFor([&] { return h.connection.isConnected(0); }, 10000));
    RelayTestProfile profile; QString error;
    QVERIFY2(coilProfile(true, 1, &profile, &error), qPrintable(error));
    profile.caseRule.cycleCount = 1000;
    QVERIFY(h.workflow.startBatch({0}, {profile}));
    QVERIFY(waitFor([&] { return h.prepares() == 1; }));
    const auto target = h.power.property("target").toDouble(); h.power.voltageReady(target, target);
    QVERIFY(waitFor([&] { return h.started.count() == 1; }));
    simulator.write("fault 1\n");
    QVERIFY2(waitFor([&] { return h.finished.count() == 1; }, 10000), output.constData());
    QVERIFY(!h.finished.first().at(1).toBool());
    QVERIFY(output.contains("inject fault 0x0301"));
    QCOMPARE(h.outputOffs(), 1);
    const auto task = startedTask(h.started, 0);
    SubTaskHistoryRow stored; QVERIFY(SubTaskRepo::findHistoryById(task.subTaskId, &stored));
    QCOMPARE(stored.result, QStringLiteral("FAIL"));
    simulator.write("quit\n"); QVERIFY(simulator.waitForFinished(5000));
    QCOMPARE(simulator.exitCode(), 0);
}

void BoardSimulatorTest::executableEightSlotsThousandRoundsTwice()
{
    const QString executable = QCoreApplication::applicationDirPath() + QStringLiteral("/BoardSimulator.exe");
    QVERIFY2(QFile::exists(executable), "Build BoardSimulator before running the full test");
    Harness h;
    QVERIFY(h.connection.startTcpServer(0));
    QVERIFY(waitFor([&] { return h.connection.isListening(); }, 3000));
    const QString artifacts = qEnvironmentVariable("BOARD_SIM_ARTIFACT_DIR",
        QCoreApplication::applicationDirPath() + QStringLiteral("/simulator-qa"));
    QVERIFY(QDir().mkpath(artifacts));
    QFile trace(QDir(artifacts).filePath(QStringLiteral("stress-simulator.log")));
    QVERIFY(trace.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QFile summary(QDir(artifacts).filePath(QStringLiteral("stress-summary.csv")));
    QVERIFY(summary.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QTextStream rows(&summary); rows << "batch,slot,cycles,records,result,fail_mask,elapsed_ms,max_event_gap_ms\n";
    QProcess simulator;
    simulator.setProcessChannelMode(QProcess::MergedChannels);
    QByteArray recent;
    const auto drain = [&] {
        const auto bytes = simulator.readAllStandardOutput(); trace.write(bytes);
        recent.append(bytes); if (recent.size() > 65536) recent = recent.last(65536);
    };
    connect(&simulator, &QProcess::readyReadStandardOutput, &simulator, drain);
    struct StopProcess { QProcess &process; ~StopProcess() {
        if (process.state() == QProcess::NotRunning) return;
        process.write("quit\n");
        if (!process.waitForFinished(3000)) { process.kill(); process.waitForFinished(3000); }
    }} stopProcess{simulator};
    simulator.start(executable, {"--port", QString::number(h.connection.listenPort()),
        "--boards", "8", "--heartbeat", "200", "--step-ms", "2",
        "--phase-ms", "3", "--cycle-delay", "10", "--cycles", "1000"});
    QVERIFY2(simulator.waitForStarted(5000), qPrintable(simulator.errorString()));
    QVERIFY2(waitFor([&] { for (int slot = 0; slot < 8; ++slot)
        if (!h.connection.isConnected(slot)) return false; return true; }, 15000), recent.constData());
    QSignalSpy errors(&h.workflow, &RelayTestWorkflowService::errorOccurred);
    QSet<QString> reportNumbers;
    for (int batch = 1; batch <= 2; ++batch) {
        if (batch == 2) {
            recent.clear(); simulator.write("fail 2 1\n");
            QVERIFY2(waitFor([&] { return recent.contains("fail=[1]"); }, 5000), recent.constData());
        }
        QList<int> slotIndices; QList<RelayTestProfile> profiles;
        for (int slot = 0; slot < 8; ++slot) {
            RelayTestProfile profile; QString error;
            QVERIFY2(coilProfile(true, batch * 100 + slot, &profile, &error), qPrintable(error));
            profile.caseRule.cycleCount = 1000;
            slotIndices.append(slot); profiles.append(profile);
        }
        const int firstStarted = h.started.count();
        const int firstFinished = h.finished.count();
        QElapsedTimer elapsed, eventClock; elapsed.start(); eventClock.start();
        qint64 maxGap = 0;
        QTimer eventProbe;
        connect(&eventProbe, &QTimer::timeout, &eventProbe, [&] {
            maxGap = qMax(maxGap, eventClock.restart());
        });
        eventProbe.start(10);
        QVERIFY(h.workflow.startBatch(slotIndices, profiles));
        QVERIFY2(h.answerVoltageRequests(firstFinished + 8, 180000), recent.constData());
        eventProbe.stop();
        QCOMPARE(h.startFailed.count(), 0); QCOMPARE(h.started.count(), firstStarted + 8);
        QCOMPARE(h.finished.count(), firstFinished + 8);
        for (int i = firstStarted; i < h.started.count(); ++i) {
            const auto task = startedTask(h.started, i);
            const auto records = MeasureRecordRepo::findBySubTask(task.subTaskId);
            QCOMPARE(records.size(), 1000 * kRecordsPerCycle);
            QHash<int, int> cycleCounts; QSet<QString> uniqueMeasurements;
            for (const auto &record : records) {
                ++cycleCounts[record.cycleNo()];
                uniqueMeasurements.insert(QStringLiteral("%1/%2/%3")
                    .arg(record.cycleNo()).arg(record.itemBit()).arg(record.channel()));
            }
            QCOMPARE(cycleCounts.size(), 1000); QCOMPARE(uniqueMeasurements.size(), records.size());
            for (int cycle = 1; cycle <= 1000; ++cycle) QCOMPARE(cycleCounts.value(cycle), kRecordsPerCycle);
            SubTaskHistoryRow stored; QVERIFY(SubTaskRepo::findHistoryById(task.subTaskId, &stored));
            QCOMPARE(stored.completedCycleCount, 1000); QCOMPARE(stored.plannedCycleCount, 1000);
            const bool expectedPass = !(batch == 2 && task.slot == 1);
            QCOMPARE(stored.result, expectedPass ? QStringLiteral("PASS") : QStringLiteral("FAIL"));
            reportNumbers.insert(stored.reportNo);
            QList<QVariant> args;
            for (int j = firstFinished; j < h.finished.count(); ++j)
                if (h.finished.at(j).at(0).toInt() == task.slot) { args = h.finished.at(j); break; }
            QVERIFY(!args.isEmpty());
            QCOMPARE(args.at(1).toBool(), expectedPass);
            QCOMPARE(args.at(2).toInt(), 1000);
            QCOMPARE(args.at(3).toUInt(), expectedPass ? 0U : 2U);
            rows << batch << ',' << task.slot + 1 << ",1000," << records.size() << ',' << stored.result
                 << ',' << args.at(3).toUInt() << ',' << elapsed.elapsed() << ',' << maxGap << '\n';
        }
        rows.flush(); trace.flush();
        QCOMPARE(errors.count(), 0); QCOMPARE(h.outputOffs(), batch);
        qInfo() << "SIM_STRESS batch=" << batch << "boards=8 cycles=1000 records=320000 elapsed_ms="
                << elapsed.elapsed() << "max_event_gap_ms=" << maxGap;
    }
    QCOMPARE(reportNumbers.size(), 16);
    const QString databaseCopy = QDir(artifacts).filePath(QStringLiteral("stress-results-%1.db")
        .arg(QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz")));
    auto backup = Database::instance()->prepare(QStringLiteral("VACUUM INTO ?"));
    backup.addBindValue(databaseCopy); QVERIFY2(backup.exec(), qPrintable(backup.lastError().text()));
    simulator.write("status\nquit\n");
    QVERIFY(simulator.waitForFinished(5000)); drain();
    QCOMPARE(simulator.exitStatus(), QProcess::NormalExit); QCOMPARE(simulator.exitCode(), 0);
    qInfo().noquote() << "SIM_STRESS database=" << databaseCopy;
}

QTEST_GUILESS_MAIN(BoardSimulatorTest)
#include "board_simulator_test.moc"
