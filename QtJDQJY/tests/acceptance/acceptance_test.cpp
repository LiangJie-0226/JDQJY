#include <QtTest>
#include <QApplication>
#include <QTcpSocket>
#include "protocol/BacpHeartbeatCodec.h"
#include <QTemporaryDir>
#include <QQuickItem>
#include <QQmlEngine>
#include <QFontDatabase>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QSqlQuery>
#include <QSqlError>
#include <QDir>
#include <QFile>
#include <QElapsedTimer>
#include <QTimer>
#include <QThread>
#include <QProcess>
#include <QProcessEnvironment>
#include "ui/MainWindow.h"
#include "ui/view/TaskExecuteView.h"
#include "ui/view/HistoryView.h"
#include "service/TaskRecoveryStore.h"
#include "persist/Repository/CalibTaskRepo.h"
#include "persist/Repository/SubTaskMetricRuleRepo.h"
#include "model/CalibTask.h"
#include "model/SubTask.h"
#include "ui/view/TaskMetricDialog.h"
#include "ui/widget/IndustrialFilePicker.h"
#include "service/AuthService.h"
#include "service/RelayTestProfileService.h"
#include "service/RelayTestWorkflowService.h"
#include "service/TaskMetricService.h"
#include "service/HistoryService.h"
#include "service/ReportService.h"
#include "service/MeasurementWriter.h"
#include "comm/DeviceConnectionService.h"
#include "persist/Database.h"
#include "persist/Schema.h"
#include "persist/Repository/MeasureRecordRepo.h"
#include "persist/Repository/SubTaskRepo.h"
#include "util/Settings.h"
#include "util/Logger.h"
#include "util/ThemeManager.h"
#include "board_simulator.h"
#include <memory>
#include <cmath>
#ifdef Q_OS_WIN
#include <windows.h>
#include <psapi.h>
#endif
#include "WriterCrashHarness.h"
namespace {
#ifdef Q_OS_WIN
class EnduranceAwakeGuard final {
public:
    explicit EnduranceAwakeGuard(bool enabled) : m_active(enabled) {
        if (enabled)
            m_ok = SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED) != 0;
    }
    ~EnduranceAwakeGuard() { if (m_active && m_ok) SetThreadExecutionState(ES_CONTINUOUS); }
    bool ok() const { return m_ok; }
private:
    bool m_active = false;
    bool m_ok = true;
};
#endif
QString outputPath(const QString &name) { const auto dir=qEnvironmentVariable("ACCEPTANCE_DIR",QCoreApplication::applicationDirPath()); QDir().mkpath(dir);return QDir(dir).filePath(name); }
void json(const QString &name,const QJsonObject &value) { QFile file(outputPath(name)); if(file.open(QIODevice::WriteOnly))file.write(QJsonDocument(value).toJson()); }
double percentile(QList<qint64> values,double quantile=.95) { if(values.isEmpty())return -1;std::sort(values.begin(),values.end());return values[qBound(0,int(std::ceil(values.size()*quantile))-1,int(values.size())-1)]; }
QJsonObject resources() {
    QJsonObject result;
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS_EX memory{}; memory.cb=sizeof(memory);
    if(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),sizeof(memory))) {result["privateBytes"]=double(memory.PrivateUsage);result["workingSet"]=double(memory.WorkingSetSize);}
    FILETIME created,ended,kernel,user;
    if(GetProcessTimes(GetCurrentProcess(),&created,&ended,&kernel,&user)) {
        ULARGE_INTEGER k{},u{}; k.LowPart=kernel.dwLowDateTime;k.HighPart=kernel.dwHighDateTime;u.LowPart=user.dwLowDateTime;u.HighPart=user.dwHighDateTime;
        result["cpuSeconds"]=double(k.QuadPart+u.QuadPart)/1e7;
    }
#endif
    return result;
}
}
class AcceptanceTest : public QObject {
    Q_OBJECT
    QTemporaryDir directory;
private slots:
    void initTestCase() {
        Logger::init(outputPath("logs"));
        QVERIFY(directory.isValid()); QString error;
        const auto databasePath=qEnvironmentVariableIsSet("ACCEPTANCE_ENDURANCE_MS") ? outputPath("endurance.db") : directory.filePath("acceptance.db");
        QVERIFY2(Schema::ensureInitialized(databasePath,&error),qPrintable(error));
        QFontDatabase::addApplicationFont("C:/Windows/Fonts/msyh.ttc"); QFontDatabase::addApplicationFont("C:/Windows/Fonts/msyhbd.ttc");
        QGuiApplication::setFont(QFont("Microsoft YaHei",9));
        qmlRegisterSingletonType<IndustrialFilePicker>("Relay.Ui",1,0,"IndustrialFilePicker",[](QQmlEngine*,QJSEngine*)->QObject*{return new IndustrialFilePicker;});
        auto *settings=Settings::instance();settings->setValue("archive/enabled",false);settings->setValue("device/port",0);settings->setValue("ui/displayMode","touch");
        settings->setValue("power_supply/simulationEnabled",true);settings->setValue("power_supply/simulationScenario","正常");settings->setValue("power_supply/simulationRiseMs",0);
        settings->setValue("power_supply/pollIntervalMs",50);settings->setValue("power_supply/stableSamples",1);settings->setValue("power_supply/readyTimeoutMs",3000);
        ThemeManager::instance()->loadTheme("dark_industrial");
    }
    void receiveCreditAndPause() {
        DeviceConnectionService connection;QVERIFY(connection.startTcpServer(0));QTRY_VERIFY(connection.listenPort()>0);
        QTcpSocket client;client.connectToHost(QHostAddress::LocalHost,connection.listenPort());QTRY_COMPARE(client.state(),QAbstractSocket::ConnectedState);
        client.write(BacpHeartbeatCodec::buildHeartbeatRequest(1,1));QTRY_VERIFY(connection.isConnected(0));
        QByteArray received;int maxChunk=0;
        connect(&connection,&DeviceConnectionService::rawDataReceived,this,[&](int slot,const QByteArray &data){if(slot==0){received+=data;maxChunk=qMax(maxChunk,int(data.size()));}});
        connection.setReceptionPaused(true);QTest::qWait(30);
        const QByteArray payload(65536,'x');client.write(payload);QTest::qWait(50);QVERIFY(received.isEmpty());
        connection.setReceptionPaused(false);QTRY_COMPARE_WITH_TIMEOUT(received.size(),payload.size(),5000);QCOMPARE(received,payload);QVERIFY(maxChunk<=4096);
    }
    void loginPermissionsAndNavigation() {
        auto *auth=AuthService::instance();QVERIFY(!auth->login("admin","bad").isValid());QVERIFY(auth->login("admin","admin123").isValid());
        MainWindow window; QVERIFY(window.rootObject());window.show();window.setWindowState(Qt::WindowNoState);window.resize(1024,600);QTest::qWait(100);
        QList<qint64> times;
        for(int i=0;i<100;++i) {QElapsedTimer timer;timer.start();QVERIFY(QMetaObject::invokeMethod(&window,"switchView",Q_ARG(int,i%5)));QTest::qWait(1);times.append(timer.elapsed());}
        QVERIFY(auth->createUser("acceptance-operator","testpass","tester","operator"));auth->logout();QVERIFY(auth->login("acceptance-operator","testpass").isValid());
        QVERIFY(QMetaObject::invokeMethod(&window,"switchView",Q_ARG(int,4)));QCOMPARE(window.rootObject()->property("currentPage").toInt(),0);
        auth->logout();QVERIFY(auth->login("admin","admin123").isValid());
        json("navigation.json",{{"samples",times.size()},{"eventAndPaintWaitP95Ms",percentile(times)},{"maxMs",*std::max_element(times.begin(),times.end())},{"permissionCheck","operator settings denied"}});
    }
    void deletingMainTaskCascadesOnlyAfterItEnds() {
        CalibTask batch;
        batch.setRelayModel("DELETE-TEST");
        batch.setOperatorName("acceptance");
        batch.setStatus("RUNNING");
        QVERIFY(CalibTaskRepo::insert(&batch));
        QStringList children;
        for (int slot = 0; slot < 2; ++slot) {
            SubTask task;
            task.setCalibTaskId(batch.id());
            task.setRelaySn(QStringLiteral("DELETE-%1").arg(slot));
            task.setSlot(slot);
            const auto id = SubTaskRepo::insert(&task);
            QVERIFY(!id.isEmpty());
            children.append(id);
            MeasureRecord record;
            record.setSubTaskId(id);
            record.setCycleNo(1);
            record.setItemBit(0);
            record.setItemName("power");
            record.setSlot(slot);
            QVERIFY(MeasureRecordRepo::insert(&record));
            auto snapshot = Database::instance()->prepare(
                "INSERT INTO task_execution_snapshot(sub_task_id,profile) VALUES(?,X'01')");
            snapshot.addBindValue(id);
            QVERIFY(snapshot.exec());
        }
        HistoryService history;
        QString error;
        QVERIFY(!history.deleteBatch(batch.id(), &error));
        for (const auto &id : children) {
            QCOMPARE(MeasureRecordRepo::findBySubTask(id).size(), 1);
            QVERIFY(SubTaskRepo::markAborted(id));
        }
        QVERIFY(CalibTaskRepo::refreshSummary(batch.id()));
        QStringList deleted;
        QVERIFY2(history.deleteBatch(batch.id(), &error, &deleted), qPrintable(error));
        QCOMPARE(deleted.size(), children.size());
        QVERIFY(!history.deleteBatch(batch.id(), &error));
        for (const auto &id : children) {
            QVERIFY(deleted.contains(id));
            SubTask task;
            QVERIFY(!SubTaskRepo::findById(id, &task));
            QVERIFY(MeasureRecordRepo::findBySubTask(id).isEmpty());
            auto snapshot = Database::instance()->prepare(
                "SELECT COUNT(*) FROM task_execution_snapshot WHERE sub_task_id=?");
            snapshot.addBindValue(id);
            QVERIFY(snapshot.exec() && snapshot.next());
            QCOMPARE(snapshot.value(0).toInt(), 0);
        }
    }

    void reportCompletionRequiresEveryPlannedRound() {
        QQuickView view;
        view.setSource(QUrl("qrc:/qml/HistoryReports.qml"));
        QCOMPARE(view.status(), QQuickView::Ready);
        const auto state = [&](const char *function, const QVariantMap &data) {
            QVariant result;
            QMetaObject::invokeMethod(view.rootObject(), function, Q_RETURN_ARG(QVariant, result),
                                      Q_ARG(QVariant, QVariant(data)));
            return result.toString();
        };
        QVariantMap child{{"result", "FAIL"}, {"completedRounds", 26}, {"plannedRounds", 1000}};
        QVariantMap batch{{"calibStatus", "COMPLETED"}, {"children", QVariantList{child}}};
        QCOMPARE(state("reportState", child), QStringLiteral("未完成"));
        QCOMPARE(state("batchState", batch), QStringLiteral("未完成"));
        batch["calibStatus"] = "PENDING";
        QCOMPARE(state("batchState", batch), QStringLiteral("试验中"));
        batch["calibStatus"] = "RUNNING";
        QCOMPARE(state("batchState", batch), QStringLiteral("试验中"));
        batch["archived"] = true;
        QCOMPARE(state("batchState", batch), QStringLiteral("已归档"));
        batch["archived"] = false;
        batch["calibStatus"] = "COMPLETED";
        child["completedRounds"] = 1000;
        batch["children"] = QVariantList{child};
        QCOMPARE(state("reportState", child), QStringLiteral("已完成"));
        QCOMPARE(state("batchState", batch), QStringLiteral("已完成"));
    }

    void allPagesScreenAndThemeMatrix() {
        QVERIFY(AuthService::instance()->login("admin","admin123").isValid());
        MainWindow window;QVERIFY(window.rootObject());window.show();window.setWindowState(Qt::WindowNoState);
        QJsonArray evidence;
        for(const auto &theme:{QString("dark_industrial"),QString("light")}) {
            ThemeManager::instance()->loadTheme(theme);
            for(const auto &size:QList<QSize>{{1024,600},{1280,800},{1366,768},{1920,1080}}) {
                window.resize(size);window.rootObject()->setProperty("touchMode",size.width()<=1280);
                for(int page=-1;page<5;++page) {
                    if(page<0)window.rootObject()->setProperty("homeOpen",true);
                    else QVERIFY(QMetaObject::invokeMethod(&window,"switchView",Q_ARG(int,page)));
                    QTest::qWait(30);
                    if(page==2) {
                        auto *list=window.rootObject()->findChild<QQuickItem*>("relayModelList"); QVERIFY(list);
                        QVERIFY2(list->height()>=88,"型号列表必须至少完整显示一个可选择行");
                    }
                    const auto frame=window.grabWindow();QVERIFY(!frame.isNull());
                    const auto name=QStringLiteral("page-%1-%2x%3-%4.png").arg(theme).arg(size.width()).arg(size.height()).arg(page);
                    QVERIFY(frame.save(outputPath(name)));
                    evidence.append(QJsonObject{{"theme",theme},{"width",size.width()},{"height",size.height()},{"page",page},{"screenshot",name}});
                }
            }
        }
        json("pages-matrix.json",{{"cases",evidence}});
        ThemeManager::instance()->loadTheme("dark_industrial");
    }
    void guiAgingThroughputAndLatency() {
#ifdef Q_OS_WIN
        EnduranceAwakeGuard awake(qEnvironmentVariableIsSet("ACCEPTANCE_ENDURANCE_MS"));
        QVERIFY2(awake.ok(), "无法请求测试期间保持系统唤醒");
#endif
        QVERIFY(AuthService::instance()->login("admin","admin123").isValid());
        MainWindow window; QVERIFY(window.rootObject());window.show();window.setWindowState(Qt::WindowNoState);window.resize(1024,600);
        QVERIFY(QMetaObject::invokeMethod(&window,"switchView",Q_ARG(int,0)));
        auto *connection=window.findChild<DeviceConnectionService*>();auto *workflow=window.findChild<RelayTestWorkflowService*>();auto *workbench=window.findChild<TaskExecuteView*>();
        QVERIFY(connection && workflow && workbench); QTRY_VERIFY_WITH_TIMEOUT(connection->listenPort()>0,3000);
        QStringList workflowErrors;
        connect(workflow,&RelayTestWorkflowService::errorOccurred,this,[&](const QString &message){workflowErrors.append(message);json("workflow-errors.json",{{"errors",QJsonArray::fromStringList(workflowErrors)}});});
        QList<std::shared_ptr<SimBoard>> boards;
        for(int i=0;i<8;++i) {SimBoardOptions options;options.boardId=i+1;options.port=connection->listenPort();options.heartbeatMs=200;options.stepDelayMs=0;options.phaseDelayMs=0;options.cycleDelayCapMs=qEnvironmentVariableIsSet("ACCEPTANCE_ENDURANCE_MS") ? 1000 : 0;boards.append(std::make_shared<SimBoard>(options));boards.last()->open();}
        for (int slot = 0; slot < 8; ++slot)
            QTRY_VERIFY_WITH_TIMEOUT(connection->isConnected(slot), 5000);
        RelayTestProfileService profileService; RelayTestProfile base;QString error;
        const auto catalog=profileService.catalog(&error); QVERIFY(!catalog.isEmpty());
        int modelId=-1;for(const auto &model:catalog)if(model.code=="MY4N-02-DC24")modelId=model.id;
        QVERIFY2(profileService.resolve(modelId,3,&base,&error),qPrintable(error));base.caseRule.cycleCount=1000;
        const qint64 enduranceMs=qEnvironmentVariable("ACCEPTANCE_ENDURANCE_MS").toLongLong();
        base.caseRule.cycleDelayMs=enduranceMs>0 ? 1000 : 0;
        if (enduranceMs <= 0) {
            QTRY_VERIFY(connection->isConnected(1));
            auto *configuration = window.rootObject()->findChild<QQuickItem *>("slotConfiguration");
            QVERIFY(configuration);
            QVERIFY(QMetaObject::invokeMethod(workbench, "showSlotConfiguration", Q_ARG(int, 1)));
            const auto secondSerial = configuration->property("serial").toString();
            QVERIFY(QMetaObject::invokeMethod(configuration, "cancelRequested"));
            QVERIFY(QMetaObject::invokeMethod(workbench, "showSlotConfiguration", Q_ARG(int, 0)));
            configuration->setProperty("initialModel", modelId);
            configuration->setProperty("initialCase", base.testCaseId);
            QVERIFY(QMetaObject::invokeMethod(configuration, "resetSelection"));
            QCOMPARE(configuration->property("caseId").toInt(), base.testCaseId);
            QVERIFY(configuration->property("profileValid").toBool());
            QVERIFY(QMetaObject::invokeMethod(configuration, "cancelRequested"));
            auto *toolbar = window.rootObject()->findChild<QQuickItem *>("workbenchToolbar");
            QVERIFY(toolbar);
            QVERIFY(QMetaObject::invokeMethod(toolbar, "batchCaseRequested", Q_ARG(int, base.testCaseId)));
            QCOMPARE(toolbar->property("batchCaseId").toInt(), base.testCaseId);
            QVERIFY(QMetaObject::invokeMethod(workbench, "showSlotConfiguration", Q_ARG(int, 1)));
            QCOMPARE(configuration->property("initialCase").toInt(), base.testCaseId);
            QCOMPARE(configuration->property("serial").toString(), secondSerial);
            QVERIFY(QMetaObject::invokeMethod(configuration, "cancelRequested"));
        }
        QList<qint64> gaps,frameDelays;QElapsedTimer clock;clock.start();qint64 lastTick=clock.elapsed(),pendingFrame=-1;int frameCount=0;
        QTimer timer;timer.setInterval(20);connect(&timer,&QTimer::timeout,this,[&]{const auto now=clock.elapsed();gaps.append(now-lastTick);if(gaps.size()>12000)gaps.removeFirst();lastTick=now;});timer.start();
        connect(workflow,&RelayTestWorkflowService::stateChanged,this,[&](int,quint8,quint8,quint16,quint16){if(pendingFrame<0)pendingFrame=clock.elapsed();});
        connect(&window,&QQuickWindow::frameSwapped,this,[&]{++frameCount;if(pendingFrame>=0){frameDelays.append(clock.elapsed()-pendingFrame);if(frameDelays.size()>12000)frameDelays.removeFirst();pendingFrame=-1;}});
        QSignalSpy started(workflow,&RelayTestWorkflowService::testStarted),finished(workflow,&RelayTestWorkflowService::testFinished),failed(workflow,&RelayTestWorkflowService::testStartFailed);
        QFile resourceFile(outputPath("resources.csv"));QVERIFY(resourceFile.open(QIODevice::WriteOnly));resourceFile.write("elapsed_ms,cpu_seconds,private_bytes,working_set,event_gap_p95_ms,event_gap_max_ms\n");
        const auto sample=[&] {
            const auto current=resources();
            resourceFile.write(QStringLiteral("%1,%2,%3,%4,%5,%6\n").arg(clock.elapsed()).arg(current.value("cpuSeconds").toDouble(),0,'f',6)
                .arg(current.value("privateBytes").toDouble(),0,'f',0).arg(current.value("workingSet").toDouble(),0,'f',0)
                .arg(percentile(gaps)).arg(gaps.isEmpty()?0:*std::max_element(gaps.begin(),gaps.end())).toUtf8());resourceFile.flush();
        };
        QTimer sampler;sampler.setInterval(5000);connect(&sampler,&QTimer::timeout,this,sample);sampler.start();sample();
        // 并发导航与报告查询，不只测试工作台静止画面。
        int navigationIndex=0;QList<qint64> concurrentNavigation;
        QTimer navigator;navigator.setInterval(2000);connect(&navigator,&QTimer::timeout,this,[&]{
            QElapsedTimer elapsed;elapsed.start();QMetaObject::invokeMethod(&window,"switchView",Q_ARG(int,(navigationIndex++%3)==1 ? 1 : 0));
            concurrentNavigation.append(elapsed.elapsed());if(concurrentNavigation.size()>12000)concurrentNavigation.removeFirst();
        });navigator.start();
        QJsonArray batches;
        for(int batchIndex=0;batchIndex<2 || (enduranceMs>0 && clock.elapsed()<enduranceMs);++batchIndex) {
            QList<int> indices;QList<RelayTestProfile> profiles;
            for(int slot=0;slot<8;++slot){indices.append(slot);auto p=base;p.dutSerial=QStringLiteral("ACC-%1-%2").arg(batchIndex).arg(slot);profiles.append(p);}
            QVERIFY2(workbench->prepareBatchReportRetry(indices,profiles,&error),qPrintable(error));
            const auto begin=clock.elapsed();QVERIFY(QMetaObject::invokeMethod(workbench,"handleActionButtonClicked"));
            QTRY_VERIFY_WITH_TIMEOUT(finished.count()>=(batchIndex+1)*8 || failed.count()>0,int(enduranceMs>0 ? 1200000 : 180000));
            QCOMPARE(failed.count(),0);QCOMPARE(finished.count(),(batchIndex+1)*8);QCOMPARE(started.count(),(batchIndex+1)*8);
            QJsonArray tasks; qint64 total=0;
            for(int i=batchIndex*8;i<(batchIndex+1)*8;++i){const auto args=started.at(i);const auto id=args.at(4).toString();auto count=Database::instance()->prepare("SELECT COUNT(*) FROM measure_record WHERE sub_task_id=?");count.addBindValue(id);QVERIFY(count.exec()&&count.next());const auto records=count.value(0).toLongLong();if(records!=40000) json("incomplete-run.json",{{"records",records},{"finishedEvents",finished.count()},{"errors",QJsonArray::fromStringList(workflowErrors)},{"eventLoopGapMaxMs",gaps.isEmpty()?0:*std::max_element(gaps.begin(),gaps.end())}});QCOMPARE(records,qint64(40000));total+=records;tasks.append(QJsonObject{{"slot",args.at(0).toInt()},{"subTaskId",id},{"records",records}});}
            QCOMPARE(total,qint64(320000));batches.append(QJsonObject{{"batch",batchIndex},{"elapsedMs",clock.elapsed()-begin},{"records",total},{"tasks",tasks}});
            sample();
            json("live-status.json",{{"elapsedMs",clock.elapsed()},{"requiredDurationMs",enduranceMs},{"completedBatches",batches.size()},{"completedRecords",double(batches.size())*320000},{"resources",resources()},{"databasePath",Database::instance()->filePath()}});
            QVERIFY(QMetaObject::invokeMethod(&window,"switchView",Q_ARG(int,0)));
            QVERIFY(window.grabWindow().save(outputPath(QStringLiteral("aging-batch-%1.png").arg(batchIndex))));
        }
        navigator.stop();sampler.stop();sample();timer.stop();json("gui-throughput.json",{{"batches",batches},{"eventLoopGapP95Ms",percentile(gaps)},{"eventLoopGapMaxMs",gaps.isEmpty()?0:*std::max_element(gaps.begin(),gaps.end())},{"frameDelayP95Ms",percentile(frameDelays)},{"concurrentNavigationP95Ms",percentile(concurrentNavigation)},{"concurrentNavigationSamples",concurrentNavigation.size()},{"frameSamples",frameDelays.size()},{"frames",frameCount},{"resources",resources()}});
        // 保留压力库供后续百万记录/查询和导出验收使用。
        auto checkpoint=Database::instance()->exec("PRAGMA wal_checkpoint(FULL)");checkpoint.finish();
        if(enduranceMs<=0) {QFile::remove(outputPath("gui-acceptance.db"));QVERIFY(QFile::copy(Database::instance()->filePath(),outputPath("gui-acceptance.db")));}
        for(int i=0;i<finished.size();++i) QVERIFY(finished.at(i).at(1).toBool());
        QVERIFY(percentile(concurrentNavigation)<=300);
        QVERIFY(gaps.isEmpty() || *std::max_element(gaps.begin(),gaps.end())<1000);
        QVERIFY(percentile(frameDelays)<=1000);
        QVERIFY(resources().value("privateBytes").toDouble()<=1024.0*1024*1024);
        for(const auto &board:boards)board->close();
    }
    void historyAndExportAtMillionRows() {
        const auto path=outputPath("gui-acceptance.db");QVERIFY2(QFileInfo::exists(path),"先执行guiAgingThroughputAndLatency生成验收数据");
        QVERIFY(Database::instance()->open(path));
        auto source=Database::instance()->exec("SELECT sub_task_id FROM sub_task ORDER BY sub_task_id LIMIT 1");QVERIFY(source.next());const auto sourceId=source.value(0).toString();source.finish();
        auto before=Database::instance()->exec("SELECT COUNT(*) FROM measure_record");QVERIFY(before.next());const auto initial=before.value(0).toLongLong();before.finish();
        if(initial<1000000) {
            for(int batchIndex=0;batchIndex<2;++batchIndex) {
                CalibTask batch;batch.setRelayModel("PERFORMANCE");batch.setOperatorName("acceptance");batch.setCycleCount(1000);batch.setStatus("COMPLETED");QVERIFY(CalibTaskRepo::insert(&batch));
                RelayTestProfile profile;QVERIFY(TaskRecoveryStore::loadProfile(sourceId,&profile));
                for(int slot=0;slot<8;++slot) {
                    SubTask child;QVERIFY(SubTaskRepo::findById(sourceId,&child));child.setCalibTaskId(batch.id());child.setReportNo(QString());child.setSlot(slot);child.setRelaySn(QStringLiteral("PERF-%1-%2").arg(batchIndex).arg(slot));
                    const auto id=SubTaskRepo::insert(&child);QVERIFY(!id.isEmpty());QVERIFY(SubTaskMetricRuleRepo::insertRules(id,profile.metrics));
                    auto copy=Database::instance()->prepare("INSERT INTO measure_record(sub_task_id,template_link_id,cycle_no,item_bit,channel,item_name,unit,std_min_snap,std_max_snap,value,valid,result,slot,timestamp_us,fault_flags) SELECT ?,template_link_id,cycle_no,item_bit,channel,item_name,unit,std_min_snap,std_max_snap,value,valid,result,?,timestamp_us,fault_flags FROM measure_record WHERE sub_task_id=?");
                    copy.addBindValue(id);copy.addBindValue(slot);copy.addBindValue(sourceId);QVERIFY2(copy.exec(),qPrintable(copy.lastError().text()));
                }
                QVERIFY(CalibTaskRepo::refreshSummary(batch.id()));
            }
        }
        auto count=Database::instance()->exec("SELECT COUNT(*) FROM measure_record");QVERIFY(count.next());const auto total=count.value(0).toLongLong();QVERIFY(total>=1000000);count.finish();
        HistoryService service;QList<qint64> queries;
        for(int i=0;i<100;++i) {HistoryQuery q;q.pageSize=10;q.page=(i%2)+1;QElapsedTimer timer;timer.start();service.totalCount(q,true);service.search(q,true);queries.append(timer.elapsed());}
        TaskMetricService metricService;TaskMetricDialog detail(&metricService,sourceId,false);QElapsedTimer load;load.start();detail.show();
        QTRY_VERIFY_WITH_TIMEOUT(detail.rootObject()->property("hasMeasurements").toBool(),30000);const auto detailMs=load.elapsed();
        const auto detailResources=resources();QVERIFY(detail.grabWindow().save(outputPath("million-record-detail.png")));detail.close();
        QQuickView view;view.setResizeMode(QQuickView::SizeRootObjectToView);view.setInitialProperties({{"touchMode",true}});view.setSource(QUrl("qrc:/qml/HistoryReports.qml"));QCOMPARE(view.status(),QQuickView::Ready);view.resize(1024,600);view.show();
        ReportService exporter;HistoryView history(&service,&exporter,nullptr,&metricService,view.rootObject());QList<qint64> pdfTimes,gaps;QElapsedTimer clock;clock.start();qint64 last=0;
        QTimer pulse;pulse.setInterval(20);connect(&pulse,&QTimer::timeout,this,[&]{gaps.append(clock.elapsed()-last);last=clock.elapsed();});pulse.start();
        for(int i=0;i<10;++i) {
            const auto file=outputPath(QStringLiteral("1000-round-report-%1.pdf").arg(i));QElapsedTimer elapsed;elapsed.start();
            QVERIFY(!QFileInfo::exists(file) || QFile::remove(file));
            QVERIFY(QMetaObject::invokeMethod(&history,"exportReport",Q_ARG(QString,sourceId),Q_ARG(QUrl,QUrl::fromLocalFile(file))));
            QTRY_VERIFY_WITH_TIMEOUT(!view.rootObject()->property("archiveBusy").toBool(),120000);
            QVERIFY2(view.rootObject()->property("feedback").toString().startsWith("报告已保存到"),qPrintable(view.rootObject()->property("feedback").toString()));
            QFile pdf(file);QVERIFY(pdf.open(QIODevice::ReadOnly));QVERIFY(pdf.read(5)=="%PDF-");QVERIFY(pdf.seek(qMax(qint64(0),pdf.size()-64)));QVERIFY(pdf.readAll().contains("%%EOF"));pdfTimes.append(elapsed.elapsed());
            json("million-row-progress.json",{{"pdfCompleted",pdfTimes.size()},{"lastPdfMs",pdfTimes.last()},{"resources",resources()}});
        }
        pulse.stop();json("million-row-performance.json",{{"records",total},{"querySamples",queries.size()},{"queryP95Ms",percentile(queries)},{"detailFirstVisibleMs",detailMs},{"detailResources",detailResources},{"pdfSamples",pdfTimes.size()},{"pdfP95Ms",percentile(pdfTimes)},{"eventLoopGapP95Ms",percentile(gaps)},{"eventLoopGapMaxMs",gaps.isEmpty()?0:*std::max_element(gaps.begin(),gaps.end())},{"resources",resources()}});
        QVERIFY(percentile(queries)<=500);QVERIFY(detailMs<=2000);QVERIFY(percentile(pdfTimes)<=30000);
    }

    void collectWhileQueryingDetailAndExporting() {
        const auto path=outputPath("gui-acceptance.db");QVERIFY(Database::instance()->open(path));
        auto count=Database::instance()->exec("SELECT COUNT(*) FROM measure_record");QVERIFY(count.next());const auto before=count.value(0).toLongLong();QVERIFY(before>=1000000);count.finish();
        auto source=Database::instance()->exec("SELECT st.sub_task_id FROM sub_task st JOIN task_execution_snapshot snap ON snap.sub_task_id=st.sub_task_id WHERE st.result='PASS' ORDER BY st.sub_task_id LIMIT 1");QVERIFY(source.next());const auto sourceId=source.value(0).toString();source.finish();
        QVERIFY(AuthService::instance()->login("admin","admin123").isValid());
        MainWindow window;QVERIFY(window.rootObject());window.show();window.setWindowState(Qt::WindowNoState);window.resize(1024,600);
        auto *connection=window.findChild<DeviceConnectionService*>();auto *workflow=window.findChild<RelayTestWorkflowService*>();auto *workbench=window.findChild<TaskExecuteView*>();
        QVERIFY(connection&&workflow&&workbench);QTRY_VERIFY_WITH_TIMEOUT(connection->listenPort()>0,3000);
        QList<std::shared_ptr<SimBoard>> boards;
        for(int i=0;i<8;++i){SimBoardOptions o;o.boardId=i+1;o.port=connection->listenPort();o.heartbeatMs=200;o.stepDelayMs=0;o.phaseDelayMs=0;o.cycleDelayCapMs=100;boards.append(std::make_shared<SimBoard>(o));boards.last()->open();}
        QTRY_VERIFY_WITH_TIMEOUT(connection->isConnected(0)&&connection->isConnected(7),5000);
        RelayTestProfile base;QVERIFY(TaskRecoveryStore::loadProfile(sourceId,&base));base.caseRule.cycleCount=1000;base.caseRule.cycleDelayMs=100;
        QList<int> indices;QList<RelayTestProfile> profiles;
        for(int i=0;i<8;++i){indices.append(i);auto p=base;p.dutSerial=QStringLiteral("CONCURRENT-%1").arg(i);profiles.append(p);}
        QString error;QVERIFY2(workbench->prepareBatchReportRetry(indices,profiles,&error),qPrintable(error));
        QSignalSpy started(workflow,&RelayTestWorkflowService::testStarted),finished(workflow,&RelayTestWorkflowService::testFinished),failed(workflow,&RelayTestWorkflowService::testStartFailed);
        QElapsedTimer clock;clock.start();qint64 last=0,pendingNavigation=-1;QList<qint64> gaps,queueSamples,navigationTimes,queryTimes,detailTimes,pdfTimes;
        QTimer sampler;sampler.setInterval(20);connect(&sampler,&QTimer::timeout,this,[&]{const auto now=clock.elapsed();gaps.append(now-last);last=now;if(auto *writer=workflow->findChild<MeasurementWriter*>())queueSamples.append(writer->pendingCount());});sampler.start();
        connect(&window,&QQuickWindow::frameSwapped,this,[&]{if(pendingNavigation>=0){navigationTimes.append(clock.elapsed()-pendingNavigation);pendingNavigation=-1;}});
        int navIndex=0;QTimer navigator;navigator.setInterval(250);connect(&navigator,&QTimer::timeout,this,[&]{if(pendingNavigation<0){pendingNavigation=clock.elapsed();QMetaObject::invokeMethod(&window,"switchView",Q_ARG(int,(navIndex++%2)==0?0:1));}});navigator.start();
        HistoryService search;TaskMetricService metric;ReportService exporter;
        QQuickView reportView;reportView.setResizeMode(QQuickView::SizeRootObjectToView);reportView.setInitialProperties({{"touchMode",true}});reportView.setSource(QUrl("qrc:/qml/HistoryReports.qml"));QCOMPARE(reportView.status(),QQuickView::Ready);reportView.resize(1024,600);reportView.show();
        HistoryView history(&search,&exporter,nullptr,&metric,reportView.rootObject());
        QTimer queryPulse;queryPulse.setInterval(100);connect(&queryPulse,&QTimer::timeout,this,[&]{if(queryTimes.size()>=100||!finished.isEmpty())return;HistoryQuery q;q.pageSize=10;q.page=(queryTimes.size()%2)+1;QElapsedTimer timer;timer.start();search.totalCount(q,true);search.search(q,true);queryTimes.append(timer.elapsed());});
        QVERIFY(QMetaObject::invokeMethod(workbench,"handleActionButtonClicked"));QTRY_COMPARE_WITH_TIMEOUT(started.size(),8,5000);queryPulse.start();
        for(int i=0;i<10;++i){
            QVERIFY2(finished.isEmpty(),"并发操作必须在八工位采集期间执行");
            if(i<5){TaskMetricDialog detail(&metric,sourceId,false);QElapsedTimer timer;timer.start();detail.show();QTRY_VERIFY_WITH_TIMEOUT(detail.rootObject()->property("hasMeasurements").toBool(),10000);detailTimes.append(timer.elapsed());detail.close();}
            const auto file=outputPath(QStringLiteral("concurrent-report-%1.pdf").arg(i));QVERIFY(!QFileInfo::exists(file)||QFile::remove(file));QElapsedTimer timer;timer.start();
            QVERIFY(QMetaObject::invokeMethod(&history,"exportReport",Q_ARG(QString,sourceId),Q_ARG(QUrl,QUrl::fromLocalFile(file))));QVERIFY(reportView.rootObject()->property("archiveBusy").toBool());
            QTRY_VERIFY_WITH_TIMEOUT(!reportView.rootObject()->property("archiveBusy").toBool(),30000);pdfTimes.append(timer.elapsed());
            QVERIFY2(reportView.rootObject()->property("feedback").toString().startsWith("报告已保存到"),qPrintable(reportView.rootObject()->property("feedback").toString()));
            QFile pdf(file);QVERIFY(pdf.open(QIODevice::ReadOnly));QVERIFY(pdf.read(5)=="%PDF-");QVERIFY(pdf.seek(qMax(qint64(0),pdf.size()-64)));QVERIFY(pdf.readAll().contains("%%EOF"));
            QVERIFY2(finished.isEmpty(),"PDF完成时采集必须仍在进行");
        }
        QTRY_VERIFY_WITH_TIMEOUT(finished.size()==8||!failed.isEmpty(),180000);sampler.stop();navigator.stop();queryPulse.stop();
        QCOMPARE(failed.size(),0);QCOMPARE(finished.size(),8);QCOMPARE(queryTimes.size(),100);QVERIFY(navigationTimes.size()>=100);QVERIFY(!queueSamples.isEmpty());
        QJsonArray tasks;
        for(const auto &args:started){const auto id=args.at(4).toString();auto q=Database::instance()->prepare("SELECT COUNT(*),COUNT(DISTINCT CAST(cycle_no AS TEXT)||':'||item_bit||':'||channel),MIN(slot),MAX(slot) FROM measure_record WHERE sub_task_id=?");q.addBindValue(id);QVERIFY(q.exec()&&q.next());QCOMPARE(q.value(0).toLongLong(),qint64(40000));QCOMPARE(q.value(1).toLongLong(),qint64(40000));QCOMPARE(q.value(2).toInt(),args.at(0).toInt());QCOMPARE(q.value(3).toInt(),args.at(0).toInt());tasks.append(QJsonObject{{"slot",args.at(0).toInt()},{"subTaskId",id},{"records",40000}});}
        for(const auto &args:finished)QVERIFY(args.at(1).toBool());
        auto *writer=workflow->findChild<MeasurementWriter*>();QVERIFY(writer);QCOMPARE(writer->pendingCount(),0);
        json("concurrent-performance.json",{{"historyRecordsBefore",before},{"elapsedMs",clock.elapsed()},{"querySamples",queryTimes.size()},{"queryP95Ms",percentile(queryTimes)},{"detailSamples",detailTimes.size()},{"detailP95Ms",percentile(detailTimes)},{"pdfSamples",pdfTimes.size()},{"pdfP95Ms",percentile(pdfTimes)},{"navigationSamples",navigationTimes.size()},{"navigationToPaintP95Ms",percentile(navigationTimes)},{"eventGapP95Ms",percentile(gaps)},{"eventGapMaxMs",*std::max_element(gaps.begin(),gaps.end())},{"queueSamples",queueSamples.size()},{"queueP95",percentile(queueSamples)},{"queueMax",*std::max_element(queueSamples.begin(),queueSamples.end())},{"queueAtCompletion",writer->pendingCount()},{"resources",resources()},{"tasks",tasks}});
        QVERIFY(percentile(queryTimes)<=500);QVERIFY(percentile(detailTimes)<=1500);QVERIFY(percentile(pdfTimes)<=30000);QVERIFY(percentile(navigationTimes)<=300);QVERIFY(*std::max_element(gaps.begin(),gaps.end())<1000);QVERIFY(percentile(queueSamples)<2048);
        QVERIFY(window.grabWindow().save(outputPath("concurrent-completed.png")));for(const auto &board:boards)board->close();
    }

    void failedPdfExportPreservesExistingFileAndAllowsRetry() {
        QVERIFY(Database::instance()->open(outputPath("gui-acceptance.db")));
        auto source=Database::instance()->exec("SELECT st.sub_task_id FROM sub_task st JOIN task_execution_snapshot snap ON snap.sub_task_id=st.sub_task_id WHERE st.result='PASS' ORDER BY st.sub_task_id LIMIT 1");QVERIFY(source.next());const auto sourceId=source.value(0).toString();source.finish();
        HistoryService search;TaskMetricService metric;ReportService exporter;
        QQuickView view;view.setResizeMode(QQuickView::SizeRootObjectToView);view.setSource(QUrl("qrc:/qml/HistoryReports.qml"));QCOMPARE(view.status(),QQuickView::Ready);view.resize(1024,600);view.show();
        HistoryView history(&search,&exporter,nullptr,&metric,view.rootObject());
        const auto file=outputPath("failure-and-retry.pdf");const QByteArray original("PREVIOUS-REPORT-MUST-SURVIVE");
        {QFile old(file);QVERIFY(old.open(QIODevice::WriteOnly));QCOMPARE(old.write(original),original.size());}
        const auto temporaries=QDir(outputPath(".")).entryList({".relay-report-*.pdf"},QDir::Files|QDir::Hidden);
#ifdef Q_OS_WIN
        struct LockedFile {
            HANDLE handle=INVALID_HANDLE_VALUE;
            void release(){if(handle!=INVALID_HANDLE_VALUE){CloseHandle(handle);handle=INVALID_HANDLE_VALUE;}}
            ~LockedFile(){release();}
        } locked;
        locked.handle=CreateFileW(reinterpret_cast<LPCWSTR>(file.utf16()),GENERIC_READ,0,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        QVERIFY(locked.handle!=INVALID_HANDLE_VALUE);
        QVERIFY(QMetaObject::invokeMethod(&history,"exportReport",Q_ARG(QString,sourceId),Q_ARG(QUrl,QUrl::fromLocalFile(file))));QVERIFY(view.rootObject()->property("archiveBusy").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(!view.rootObject()->property("archiveBusy").toBool(),30000);
        const auto failedFeedback=view.rootObject()->property("feedback").toString();
        locked.release();QVERIFY(!failedFeedback.startsWith("报告已保存到"));QVERIFY(!failedFeedback.isEmpty());
        {QFile old(file);QVERIFY(old.open(QIODevice::ReadOnly));QCOMPARE(old.readAll(),original);}
        QCOMPARE(QDir(outputPath(".")).entryList({".relay-report-*.pdf"},QDir::Files|QDir::Hidden),temporaries);
#else
        QSKIP("目标验收平台为Windows，文件占用故障使用Windows共享模式注入");
#endif
        QElapsedTimer timer;timer.start();
        QVERIFY(QMetaObject::invokeMethod(&history,"exportReport",Q_ARG(QString,sourceId),Q_ARG(QUrl,QUrl::fromLocalFile(file))));QVERIFY(view.rootObject()->property("archiveBusy").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(!view.rootObject()->property("archiveBusy").toBool(),30000);
        QVERIFY2(view.rootObject()->property("feedback").toString().startsWith("报告已保存到"),qPrintable(view.rootObject()->property("feedback").toString()));
        QByteArray validReport;{QFile result(file);QVERIFY(result.open(QIODevice::ReadOnly));validReport=result.readAll();QVERIFY(validReport.startsWith("%PDF-"));QVERIFY(validReport.right(128).contains("%%EOF"));}
        QVERIFY(!exporter.exportPdf(QStringLiteral("missing-report-id"),file));
        {QFile old(file);QVERIFY(old.open(QIODevice::ReadOnly));QCOMPARE(old.readAll(),validReport);}
        json("pdf-failure-retry.json",{{"occupiedDestinationPreserved",true},{"temporaryFilesCleaned",true},{"busyReleased",true},{"retryMs",timer.elapsed()},{"retryPdfBytes",validReport.size()},{"unknownTaskPreservedExistingPdf",true}});
    }

    void processCrashAuditsAcceptedAndCommittedRecords() {
        QJsonArray results;
        for(const auto &phase:QStringList{"buffered","sqlite-uncommitted","committed","tail","graceful"}){
            QTemporaryDir dir(outputPath("writer-crash-"+phase+"-XXXXXX"));QVERIFY(dir.isValid());dir.setAutoRemove(false);const auto path=dir.filePath("crash.db");
            QProcess child;auto environment=QProcessEnvironment::systemEnvironment();environment.insert("ACCEPTANCE_WRITER_CHILD_DB",path);environment.insert("ACCEPTANCE_WRITER_PHASE",phase);environment.remove("ACCEPTANCE_ENDURANCE_MS");child.setProcessEnvironment(environment);child.setProgram(QCoreApplication::applicationFilePath());child.setWorkingDirectory(QCoreApplication::applicationDirPath());child.setStandardOutputFile(dir.filePath("stdout.log"));child.setStandardErrorFile(dir.filePath("stderr.log"));child.start();QVERIFY(child.waitForStarted(5000));
            QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(path+".ready.json")||child.state()==QProcess::NotRunning,15000);
            QFile ready(path+".ready.json");QVERIFY2(ready.open(QIODevice::ReadOnly),qPrintable(dir.path()));const auto accepted=QJsonDocument::fromJson(ready.readAll()).object();ready.close();
            if(phase=="graceful"){QTRY_COMPARE_WITH_TIMEOUT(child.state(),QProcess::NotRunning,10000);QCOMPARE(child.exitStatus(),QProcess::NormalExit);QCOMPARE(child.exitCode(),0);}else{QVERIFY(child.state()!=QProcess::NotRunning);child.kill();QVERIFY(child.waitForFinished(5000));}
            QString error;QVERIFY2(Schema::ensureInitialized(path,&error),qPrintable(error));
            auto integrity=Database::instance()->exec("PRAGMA integrity_check");QVERIFY(integrity.next());QCOMPARE(integrity.value(0).toString(),QStringLiteral("ok"));integrity.finish();
            auto count=Database::instance()->prepare("SELECT COUNT(*),COUNT(DISTINCT cycle_no) FROM measure_record WHERE sub_task_id=?");count.addBindValue(accepted["subTaskId"].toString());QVERIFY(count.exec()&&count.next());const auto records=count.value(0).toInt();QCOMPARE(count.value(1).toInt(),records);count.finish();
            const int expected=phase=="graceful"?296:(phase=="committed"||phase=="tail"?256:0);QCOMPARE(records,expected);
            SubTask task;QVERIFY(SubTaskRepo::findById(accepted["subTaskId"].toString(),&task));QCOMPARE(task.result(),QStringLiteral("PENDING"));QVERIFY(CalibTaskRepo::recoverInterruptedTasks());QVERIFY(SubTaskRepo::findById(task.id(),&task));QCOMPARE(task.result(),QStringLiteral("ABORTED"));
            auto row=accepted;row["databasePath"]=path;row["storedAfterExit"]=records;row["acceptedMinusStored"]=accepted["accepted"].toInt()-records;row["integrityCheck"]="ok";row["resultAfterStartup"]="ABORTED";row["forcedExit"]=phase!="graceful";results.append(row);
        }
        json("writer-crash-audit.json",{{"cases",results},{"zeroLossPromised",false},{"scope","真实写入队列、未提交SQL事务、已提交、尾部缓冲与正常退出；未覆盖整机掉电"}});
    }

};
int main(int argc,char **argv) { QApplication app(argc,argv); if(qEnvironmentVariableIsSet("ACCEPTANCE_WRITER_CHILD_DB"))return runWriterCrashChild(); AcceptanceTest test;return QTest::qExec(&test,argc,argv); }
#include "acceptance_test.moc"
