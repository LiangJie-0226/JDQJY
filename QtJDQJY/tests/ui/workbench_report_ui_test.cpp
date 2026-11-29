/**
 * @file workbench_report_ui_test.cpp
 * @brief 工作台卡片与共用任务详情弹框的离屏UI回归测试。
 */
#include <QtTest>
#include "service/HistoryService.h"
#include "ui/view/HistoryView.h"
#include "service/ArchiveService.h"
#include "util/Settings.h"
#include "ui/view/TaskExecuteView.h"
#include "board_simulator.h"
#include "comm/DeviceConnectionService.h"
#include "service/PowerSupplyService.h"
#include "service/RelayTestCommandService.h"
#include "service/RelayTestProfileService.h"
#include "service/RelayTestWorkflowService.h"
#include "service/TaskMetricService.h"
#include <QJSValue>
#include <QJsonArray>
#include <QFontDatabase>
#include <QJsonObject>
#include <QJsonDocument>
#include <QDir>
#include <QPalette>
#include <QImage>
#include <QSqlQuery>
#include "persist/Schema.h"
#include "persist/Database.h"
#include "persist/Repository/CalibTaskRepo.h"
#include "persist/Repository/SubTaskRepo.h"
#include "persist/Repository/SubTaskMetricRuleRepo.h"
#include "persist/Repository/MeasureRecordRepo.h"
#include "model/CalibTask.h"
#include "model/SubTask.h"

#include <QAbstractButton>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QQuickItem>
#include <QQmlEngine>
#include <QFileInfo>
#include "ui/widget/IndustrialFilePicker.h"

#include "ui/view/TaskMetricDialog.h"

class WorkbenchReportUiTest final : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void mainTasksPaginateAndArchiveAutomatically();
    void reportDetailsEntryUsesExistingReportIdentity();
    void batchRetryPreviewsAndLoadsOnlySelectedSlots();
    void stopButtonStopsSelectedSlots();
    void sandboxLayoutMatrix();
    void sandboxProgressAndRefresh();
    void detailUsesOuterScrollAndNoPercentage();
    void archiveReportDirectoryLoads();
    void roundModelUpdatesOnlyChangedRows();
    void historyReadFailsAsynchronouslyAndCanCloseEarly();
    void simulatedPowerBadgePersistsAcrossMessages();
};

void WorkbenchReportUiTest::initTestCase()
{
    QPalette palette;
    palette.setColor(QPalette::Window,QColor("#0d182c"));
    palette.setColor(QPalette::WindowText,QColor("#e9f2ff"));
    palette.setColor(QPalette::Text,palette.windowText().color());
    palette.setColor(QPalette::Highlight,QColor("#45d8f4"));
    palette.setColor(QPalette::Mid,QColor("#36516e"));
    QGuiApplication::setPalette(palette);
    QFontDatabase::addApplicationFont(QStringLiteral("C:/Windows/Fonts/msyh.ttc"));
    QFontDatabase::addApplicationFont(QStringLiteral("C:/Windows/Fonts/msyhbd.ttc"));
    QGuiApplication::setFont(QFont(QStringLiteral("Microsoft YaHei"),9));
    qmlRegisterSingletonType<IndustrialFilePicker>("Relay.Ui",1,0,"IndustrialFilePicker",
        [](QQmlEngine *, QJSEngine *) -> QObject * { return new IndustrialFilePicker; });
}

void WorkbenchReportUiTest::detailUsesOuterScrollAndNoPercentage()
{
    TaskMetricDialog dialog(nullptr, QString(), true);
    QCOMPARE(dialog.status(), QQuickView::Ready);
    auto *page = dialog.rootObject();
    QVERIFY(page);
    dialog.updateLiveState(3U, 0U, 2U, 500U);
    QCOMPARE(page->property("liveText").toString(), QStringLiteral("执行中"));
    QVERIFY(page->setProperty("showRoundNumbers", true));
    dialog.updateLiveState(3U, 0U, 2U, 500U);
    QCOMPARE(page->property("liveText").toString(), QStringLiteral("执行中 · 第2轮"));
    dialog.updateLiveState(9U, 0U, 2U, 1000U);
    QVERIFY(page->property("liveText").toString().isEmpty());
}

void WorkbenchReportUiTest::archiveReportDirectoryLoads()
{
    QTest::failOnWarning(QRegularExpression(QStringLiteral(".*Binding loop.*")));
    qmlRegisterSingletonType<IndustrialFilePicker>("Relay.Ui", 1, 0, "IndustrialFilePicker",
        [](QQmlEngine *, QJSEngine *) -> QObject * { return new IndustrialFilePicker; });
    QQuickView view;
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl(QStringLiteral("qrc:/qml/HistoryReports.qml")));
    QCOMPARE(view.status(), QQuickView::Ready);
    auto *page = view.rootObject();
    QVERIFY(page);
    QVERIFY(page->setProperty("archivePath", QStringLiteral("archive.db")));
    QVariantList reports{QVariantMap{{"id", "task-1"}, {"reportNo", "RPT-1"},
        {"slot", 1}, {"serial", "DUT-1"}, {"result", "PASS"}}};
    QVERIFY(page->setProperty("archiveReports", reports));
    view.resize(1024, 600);
    view.show();
    QVERIFY(QMetaObject::invokeMethod(page, "showArchive"));
    QCoreApplication::processEvents();
    QVERIFY(page->property("archiveReports").toList().size() == 1);
}

void WorkbenchReportUiTest::roundModelUpdatesOnlyChangedRows()
{
    MetricRoundModel model;
    QSignalSpy resets(&model, &QAbstractItemModel::modelReset);
    QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
    QSignalSpy inserted(&model, &QAbstractItemModel::rowsInserted);
    model.updateRounds({{1, {QVariantMap{{"value", "1"}}}}}, true);
    QCOMPARE(model.rowCount(), 1);
    resets.clear();
    model.updateRounds({{2, {QVariantMap{{"value", "2"}}}}}, false);
    QCOMPARE(model.rowCount(), 2);
    QCOMPARE(inserted.count(), 1);
    QCOMPARE(changed.count(), 0);
    QCOMPARE(resets.count(), 0);
    const auto first = model.data(model.index(0), Qt::UserRole);
    model.updateRounds({{2, {QVariantMap{{"value", "corrected"}}}}}, false);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed.at(0).at(0).value<QModelIndex>().row(), 1);
    QCOMPARE(model.data(model.index(0), Qt::UserRole), first);
    model.updateRounds({{2, {QVariantMap{{"value", "corrected"}}}}}, false);
    QCOMPARE(changed.count(), 1);
    model.updateRounds({{1, {QVariantMap{{"value", "final"}}}}}, true);
    QCOMPARE(model.rowCount(), 1);
    QCOMPARE(resets.count(), 1);
    QQuickView view;
    view.setInitialProperties({{"roundModel", QVariant::fromValue(static_cast<QAbstractItemModel *>(&model))}});
    view.setSource(QUrl(QStringLiteral("qrc:/qml/TaskMetrics.qml")));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(1024, 600);
    view.show();
    auto *listing = view.rootObject()->findChild<QObject *>(QStringLiteral("metricRoundList"));
    QVERIFY(listing);
    QTRY_COMPARE(listing->property("count").toInt(), 1);
    model.updateRounds({{2, {QVariantMap{{"label", "线圈功率"}, {"value", "2"}}}}}, false);
    QTRY_COMPARE(listing->property("count").toInt(), 2);
}

void WorkbenchReportUiTest::historyReadFailsAsynchronouslyAndCanCloseEarly()
{
    TaskMetricService service;
    TaskMetricDialog dialog(&service, QStringLiteral("missing-report"), false, nullptr,
                            QStringLiteral("missing-archive-for-ui-test.db"));
    QCOMPARE(dialog.rootObject()->property("liveText").toString(), QStringLiteral("正在读取报告…"));
    QTRY_VERIFY_WITH_TIMEOUT(!dialog.rootObject()->property("errorText").toString().isEmpty(), 5000);
    QVERIFY(dialog.rootObject()->property("liveText").toString().isEmpty());
    auto *closing = new TaskMetricDialog(&service, QStringLiteral("missing-report"), false, nullptr,
                                         QStringLiteral("missing-archive-for-ui-test.db"));
    delete closing;
    // Completion must not access the destroyed view.
    QCoreApplication::processEvents();
}

void WorkbenchReportUiTest::simulatedPowerBadgePersistsAcrossMessages()
{
    QQuickView view;
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl(QStringLiteral("qrc:/qml/MainStatus.qml")));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(1024, 40); view.show();
    auto *page = view.rootObject(); QVERIFY(page);
    auto *badge = page->findChild<QQuickItem *>(QStringLiteral("simulatedPowerBadge")); QVERIFY(badge);
    QVERIFY(!badge->isVisible());
    page->setProperty("simulatedPower", true); QCoreApplication::processEvents();
    QVERIFY(badge->isVisible()); QVERIFY(badge->property("text").toString().contains(QStringLiteral("模拟电源")));
    page->setProperty("message", QStringLiteral("试验结果已保存"));
    page->setProperty("message", QString()); QCoreApplication::processEvents();
    QVERIFY(badge->isVisible());
    page->setProperty("simulatedPower", false); QCoreApplication::processEvents();
    QVERIFY(!badge->isVisible());
}


static QString artifactFolder() { return qEnvironmentVariable("LAYOUT_ARTIFACT_DIR", QCoreApplication::applicationDirPath()); }
static void saveJson(const QString &name, const QJsonValue &value) {
    QFile file(QDir(artifactFolder()).filePath(name));
    if (file.open(QIODevice::WriteOnly)) file.write(value.isArray() ? QJsonDocument(value.toArray()).toJson() : QJsonDocument(value.toObject()).toJson());
}
static QVariantList demoStations() {
    QVariantList result;
    for (int i = 0; i < 8; ++i) result.append(QVariantMap{
        {"slotIndex",i},{"selected",i==0},{"stateKey","running"},{"connected",true},
        {"recognized",true},{"modelName","Finder 55.34.9.024.0040"},{"serial",QStringLiteral("DEMO-%1").arg(i+1)},
        {"status","执行中"},{"exceededMetrics",""},{"contacts",4},{"modeText","老化测试"},
        {"parameters","24V · 1000轮"},{"progress",136},{"completedRounds",136},{"plannedRounds",1000},
        {"hasTask",true},{"running",true},{"canConfigure",false}});
    return result;
}
void WorkbenchReportUiTest::reportDetailsEntryUsesExistingReportIdentity()
{
    QQuickView view; view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setInitialProperties({{"touchMode",true}});
    view.setSource(QUrl(QStringLiteral("qrc:/qml/HistoryReports.qml"))); QCOMPARE(view.status(),QQuickView::Ready);
    view.resize(1024,600); view.show(); auto *page=view.rootObject();
    QSignalSpy details(page,SIGNAL(detailsRequested(QString)));
    QVariantMap row{{"id","source-report"},{"reportNo","DEMO-001"},{"result","ABORTED"},
        {"archived",false},{"model","演示型号"},{"serial","DEMO-SN"}};
    page->setProperty("totalCount",1);
    page->setProperty("reports",QVariantList{row}); QTest::qWait(100);
    auto findButton=[&](const QString &label) -> QQuickItem* {
        std::function<QQuickItem*(QQuickItem*)> visit=[&](QQuickItem *item)->QQuickItem* {
            if(item->inherits("QQuickAbstractButton") && item->property("text").toString()==label && item->isVisible()) return item;
            for(auto *child:item->childItems()) if(auto *found=visit(child)) return found;
            return nullptr;
        }; return visit(page);
    };
    QVERIFY(!findButton(QStringLiteral("重新试验")));
    auto *button=findButton(QStringLiteral("详情")); QVERIFY(button); QVERIFY(button->isEnabled());
    QVERIFY(button->height()>=44); QVERIFY(QMetaObject::invokeMethod(button,"clicked"));
    QCOMPARE(details.count(),1); QCOMPARE(details.first().first().toString(),QStringLiteral("source-report"));
    QVERIFY(view.grabWindow().save(QDir(artifactFolder()).filePath("report-details.png")));
    row["result"]="PENDING"; page->setProperty("reports",QVariantList{row}); QTest::qWait(100);
    QVERIFY(!findButton(QStringLiteral("重新试验")));
}

void WorkbenchReportUiTest::batchRetryPreviewsAndLoadsOnlySelectedSlots()
{
    QQuickView history; history.setResizeMode(QQuickView::SizeRootObjectToView);
    history.setInitialProperties({{"touchMode",true}});
    history.setSource(QUrl(QStringLiteral("qrc:/qml/HistoryReports.qml"))); QCOMPARE(history.status(),QQuickView::Ready);
    history.resize(1024,600); history.show(); auto *page=history.rootObject();
    QVariantList rows;
    for(int i=0;i<8;++i) rows.append(QVariantMap{{"id",QString::number(i)},{"slot",i+1},{"model","DEMO"},
        {"serial",QStringLiteral("SN-%1").arg(i+1)},{"rounds",1000},{"available",i<7},
        {"reason",i<7 ? QStringLiteral("使用原冻结参数") : QStringLiteral("工位离线")}});
    page->setProperty("retryBatchRows",rows); page->setProperty("retryBatchLabel",QStringLiteral("DEMO-BATCH"));
    QVERIFY(QMetaObject::invokeMethod(page,"showBatchRetry")); QTest::qWait(100);
    QCOMPARE(page->property("retrySelectedIds").toList().size(),7);
    QVERIFY(QMetaObject::invokeMethod(page,"selectRetry",Q_ARG(QVariant,"1"),Q_ARG(QVariant,false)));
    QCOMPARE(page->property("retrySelectedIds").toList().size(),6);
    QSignalSpy confirmed(page,SIGNAL(batchRetryConfirmed(QVariant)));
    auto *confirm=page->findChild<QQuickItem*>(QStringLiteral("confirmBatchRetryButton")); QVERIFY(confirm);
    QVERIFY(confirm->height()>=44); QVERIFY(QMetaObject::invokeMethod(confirm,"clicked"));
    QCOMPARE(confirmed.count(),1);
    const auto selected=confirmed.first().first();
    const auto ids=selected.metaType()==QMetaType::fromType<QJSValue>() ? selected.value<QJSValue>().toVariant().toList() : selected.toList();
    QCOMPARE(ids.size(),6); QVERIFY(!ids.contains(QString("1"))); QVERIFY(!ids.contains(QString("7")));
    QVERIFY(history.grabWindow().save(QDir(artifactFolder()).filePath("batch-retry-preview.png")));
    auto *list=page->findChild<QQuickItem*>(QStringLiteral("batchRetryList")); QVERIFY(list);
    QVERIFY(list->property("contentHeight").toDouble() <= list->height()+1);
    page->setProperty("retrySelectedIds",QVariantList{}); QTest::qWait(20); QVERIFY(!confirm->isEnabled());

    QQuickView view; view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setInitialProperties({{"touchMode",true}}); view.setSource(QUrl(QStringLiteral("qrc:/qml/WorkbenchPage.qml")));
    QCOMPARE(view.status(),QQuickView::Ready); view.resize(1024,500);
    TaskExecuteView workbench(nullptr,nullptr,view.rootObject());
    RelayTestProfile profile; profile.templateId=1; profile.testCaseId=1; profile.templateCode="DEMO";
    profile.templateName="演示型号"; profile.testCaseName="老化"; profile.dutSerial="DUT"; profile.contactGroups=4;
    profile.enabledMetricMask=1; profile.caseRule.metricMask=1; profile.caseRule.cycleCount=1000;
    RelayMetricRule rule; rule.itemBit=0; profile.metrics.append(rule);
    RelayWorkflowStep step; step.code="COIL"; profile.workflow.steps.append(step);
    for(int slot=0;slot<3;++slot) { workbench.onConnectionStateChanged(slot,true); workbench.onTestRestored(slot,slot+1,"old-batch",QStringLiteral("old-%1").arg(slot),profile); workbench.onTestFinished(slot,true,1,0); }
    QString error;
    auto changed=profile; changed.dutSerial="MUST-NOT-LOAD";
    QVERIFY(!workbench.prepareBatchReportRetry({0,3},{changed,changed},&error)); // 离线：不改半批
    QCOMPARE(workbench.profileForSlot(0).dutSerial,QString("DUT"));
    auto second=profile; second.dutSerial="DUT-2";
    QVERIFY(workbench.prepareBatchReportRetry({0,1},{profile,second},&error));
    QSignalSpy started(&workbench,&TaskExecuteView::startExecutionRequested);
    workbench.onConnectionStateChanged(1,false);
    QVERIFY(QMetaObject::invokeMethod(&workbench,"handleActionButtonClicked"));
    QCOMPARE(started.count(),0);
    workbench.onConnectionStateChanged(1,true);
    QVERIFY(QMetaObject::invokeMethod(&workbench,"handleActionButtonClicked"));
    QCOMPARE(started.count(),1); QCOMPARE(started.first().first().value<QList<int>>(),(QList<int>{0,1}));
    QVERIFY(!workbench.prepareBatchReportRetry({0,0},{profile,profile},&error));
    workbench.onTestStartFailed(0,"test"); workbench.onTestStartFailed(1,"test");
    auto incompatible=profile; incompatible.caseRule.ratedVoltageMv=12000;
    QVERIFY(!workbench.prepareBatchReportRetry({0,1},{profile,incompatible},&error));
    for(int slot=3;slot<8;++slot) { workbench.onConnectionStateChanged(slot,true); workbench.onTestRestored(slot,slot+1,"old",QString::number(slot),profile); workbench.onTestFinished(slot,true,1,0); }
    QList<int> allSlots; QList<RelayTestProfile> allProfiles;
    for(int slot=0;slot<8;++slot) { allSlots.append(slot); auto one=profile; one.dutSerial=QStringLiteral("DUT-%1").arg(slot); allProfiles.append(one); }
    QVERIFY(workbench.prepareBatchReportRetry(allSlots,allProfiles,&error));
    for(int slot=0;slot<8;++slot) QCOMPARE(workbench.profileForSlot(slot).dutSerial,QStringLiteral("DUT-%1").arg(slot));
    QVERIFY(QMetaObject::invokeMethod(&workbench,"handleActionButtonClicked"));
    QCOMPARE(started.count(),2); QCOMPARE(started.last().first().value<QList<int>>(),allSlots);
}

void WorkbenchReportUiTest::stopButtonStopsSelectedSlots()
{
    /* 模拟电源只在本次测试内启用：退出作用域时恢复原设置，避免影响同目录的上位机。
       原本不存在的键要删除而不是写回无效值——INI 里的 @Invalid() 会让默认值失效，上位机会把这些数值读成 0。 */
    struct SettingsRestore {
        QStringList keys{"power_supply/simulationEnabled", "power_supply/simulationRiseMs",
                         "power_supply/pollIntervalMs", "power_supply/stableSamples"};
        QVariantList before;
        ~SettingsRestore() {
            for (int i = 0; i < keys.size(); ++i) {
                if (before.at(i).isValid())
                    Settings::instance()->setValue(keys.at(i), before.at(i));
                else
                    Settings::instance()->remove(keys.at(i));
            }
        }
    } restore;
    for (const QString &key : restore.keys)
        restore.before.append(Settings::instance()->value(key));
    Settings::instance()->setValue("power_supply/simulationEnabled", true);
    Settings::instance()->setValue("power_supply/simulationRiseMs", 0);
    Settings::instance()->setValue("power_supply/pollIntervalMs", 50);
    Settings::instance()->setValue("power_supply/stableSamples", 1);

    QTemporaryDir dir; QString error;
    QVERIFY(Schema::ensureInitialized(dir.filePath("stop.db"), &error));
    /* 模拟板卡经真实 TCP 接入上位机的连接、命令和流程服务，工作台按主窗口的方式接线。 */
    DeviceConnectionService connection;
    RelayTestCommandService commands(&connection);
    PowerSupplyService power(0);
    QObject owner;
    auto *workflow = new RelayTestWorkflowService(&connection, &commands, {&power}, &owner);
    QSignalSpy started(workflow, &RelayTestWorkflowService::testStarted);
    QSignalSpy finished(workflow, &RelayTestWorkflowService::testFinished);
    QSignalSpy failures(workflow, &RelayTestWorkflowService::errorOccurred);
    QSignalSpy notes(workflow, &RelayTestWorkflowService::statusChanged);
    QVERIFY(connection.startTcpServer(0));
    QTRY_VERIFY_WITH_TIMEOUT(connection.isListening(), 3000);
    SimBoardOptions options;
    options.port = connection.listenPort();
    options.heartbeatMs = 200; options.reconnectMs = 100; options.stepDelayMs = 2;
    options.phaseDelayMs = 1; options.cycleDelayCapMs = 50; options.sweepTimeoutMs = 10000;
    options.cycleCountOverride = 200;  // 200 轮、每轮约 80 ms，保证停止时仍在运行
    SimBoard first(options);
    options.boardId = 2;
    SimBoard second(options);
    first.open(); second.open();
    QTRY_VERIFY_WITH_TIMEOUT(connection.isConnected(0) && connection.isConnected(1), 5000);

    QQuickView view; view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setInitialProperties({{"touchMode", true}});
    view.setSource(QUrl(QStringLiteral("qrc:/qml/WorkbenchPage.qml")));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(1024, 600); view.show();
    RelayTestProfileService profiles; TaskMetricService metrics;
    /* 流程服务由构造参数显式传入，与主窗口的接线方式一致。 */
    TaskExecuteView workbench(&profiles, &metrics, view.rootObject(), workflow, &owner);
    connect(&connection, &DeviceConnectionService::connectionStateChanged,
            &workbench, &TaskExecuteView::onConnectionStateChanged);
    connect(&workbench, &TaskExecuteView::startExecutionRequested, &workbench,
            [&](const QList<int> &slotIndices) {
        QList<RelayTestProfile> list;
        for (int slot : slotIndices) list.append(workbench.profileForSlot(slot));
        workflow->startBatch(slotIndices, list);
    });
    connect(workflow, &RelayTestWorkflowService::testStarted, &workbench,
            [&](int slot, quint32 taskId, quint8, const QString &calibTaskId, const QString &subTaskId) {
        workbench.onTestStarted(slot, taskId, calibTaskId, subTaskId);
    });
    connect(workflow, &RelayTestWorkflowService::testFinished, &workbench,
            [&](int slot, bool passed, int cycles, quint16 mask) {
        workbench.onTestFinished(slot, passed, cycles, mask);
    });
    connect(workflow, &RelayTestWorkflowService::testStartFailed,
            &workbench, &TaskExecuteView::onTestStartFailed);
    connect(workflow, &RelayTestWorkflowService::stateChanged,
            &workbench, &TaskExecuteView::onStateChanged);
    /* 板卡先于工作台接入：连接信号已经发出过，这里补发一次。 */
    for (int slot = 0; slot < 2; ++slot)
        if (connection.isConnected(slot))
            workbench.onConnectionStateChanged(slot, true);
    auto *page = view.rootObject();
    auto *toolbar = page->findChild<QQuickItem *>("workbenchToolbar"); QVERIFY(toolbar);
    auto *stopButton = toolbar->findChild<QQuickItem *>("stopTestButton"); QVERIFY(stopButton);
    auto *confirm = page->findChild<QQuickItem *>("confirmStopButton"); QVERIFY(confirm);
    const auto stationCards = [&] {
        return page->findChild<QQuickItem *>("workstationOverview")->property("stations").toList();
    };
    QTRY_VERIFY_WITH_TIMEOUT(workbench.profileForSlot(0).isValid()
                             && workbench.profileForSlot(1).isValid(), 5000);

    /* 与操作员在配置弹窗里的选择一致：把两个工位切到“老化测试”案例（种子 id=3），保证停止时仍在运行。 */
    int agingModel = -1;
    for (const RelayModelOption &option : profiles.catalog())
        for (const RelayTestCaseOption &entry : option.cases)
            if (entry.id == 3)
                agingModel = option.id;
    QVERIFY(agingModel > 0);
    /* 走真实的工位配置弹窗：打开、选定型号与案例、保存。 */
    auto *configuration = page->findChild<QQuickItem *>("slotConfiguration"); QVERIFY(configuration);
    for (int slot = 0; slot < 2; ++slot) {
        QVERIFY(QMetaObject::invokeMethod(&workbench, "showSlotConfiguration", Q_ARG(int, slot)));
        configuration->setProperty("initialModel", agingModel);
        configuration->setProperty("initialCase", 3);
        QMetaObject::invokeMethod(configuration, "resetSelection");
        QTRY_VERIFY_WITH_TIMEOUT(configuration->property("modelId").toInt() == agingModel
                                 && configuration->property("caseId").toInt() == 3, 3000);
        QMetaObject::invokeMethod(configuration, "saveRequested");
    }
    QCOMPARE(workbench.profileForSlot(0).caseRule.mode, RelayCaseRule::Mode::Aging);
    QCOMPARE(workbench.profileForSlot(1).caseRule.mode, RelayCaseRule::Mode::Aging);

    /* 没有工位运行时不显示停止入口。 */
    QVERIFY(!workbench.isBusy()); QVERIFY(!stopButton->isVisible());
    QVERIFY(QMetaObject::invokeMethod(&workbench, "handleActionButtonClicked"));
    QTRY_VERIFY_WITH_TIMEOUT(started.count() == 2, 20000);
    QTRY_VERIFY_WITH_TIMEOUT(first.completedCycles() >= 2 && second.completedCycles() >= 1, 15000);
    QVERIFY(workbench.isBusy()); QVERIFY(stopButton->isVisible());
    QVERIFY(stationCards().first().toMap().value("running").toBool());

    /* 1) 停止对话框列出运行中的工位并默认全选；只勾选工位 1 时，工位 2 继续运行。 */
    QVERIFY(QMetaObject::invokeMethod(stopButton, "clicked"));
    QTRY_VERIFY_WITH_TIMEOUT(page->property("stopDialogOpen").toBool(), 2000);
    /* ListView 的行不在页面的 QObject 子树里，按内容项的视觉子项取。 */
    auto *stopList = page->findChild<QQuickItem *>("stopTestList"); QVERIFY(stopList);
    QTRY_COMPARE_WITH_TIMEOUT(stopList->property("count").toInt(), 2, 3000);
    QQuickItem *stopRows = qobject_cast<QQuickItem *>(qvariant_cast<QObject *>(stopList->property("contentItem")));
    QVERIFY(stopRows);
    QList<QQuickItem *> checks;
    QTRY_VERIFY_WITH_TIMEOUT((checks = stopRows->childItems()).size() == 2, 3000);
    QTest::qWait(50);
    QVERIFY(view.grabWindow().save(QDir(artifactFolder()).filePath("stop-dialog.png")));
    /* 点“工位 2”那一行取消勾选；行的视觉顺序不保证与模型一致，按行文字定位到复选框本身。 */
    std::function<QQuickItem *(QQuickItem *)> rowWith = [&](QQuickItem *item) -> QQuickItem * {
        if (item->property("text").toString().contains(QStringLiteral("工位 2")))
            return item;
        for (QQuickItem *child : item->childItems())
            if (QQuickItem *found = rowWith(child))
                return found;
        return nullptr;
    };
    QQuickItem *secondRow = rowWith(stopRows);
    QVERIFY(secondRow);
    QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier,
                      secondRow->mapToScene(QPointF(secondRow->width() / 2, secondRow->height() / 2)).toPoint());
    QTRY_COMPARE_WITH_TIMEOUT(page->property("stopSelectedSlots").toList(), QVariantList{0}, 3000);
    QVERIFY(QMetaObject::invokeMethod(confirm, "clicked"));
    QTRY_VERIFY_WITH_TIMEOUT(finished.count() == 1, 10000);
    QCOMPARE(finished.first().at(0).toInt(), 0);
    QVERIFY(!finished.first().at(1).toBool());
    QTRY_VERIFY_WITH_TIMEOUT(first.phase() == SimBoard::Phase::Idle, 5000);
    QTest::qWait(100);
    QCOMPARE(second.phase(), SimBoard::Phase::Running);
    QCOMPARE(finished.count(), 1);
    const QVariantMap stopped = stationCards().first().toMap();
    QVERIFY2(stopped.value("status").toString().startsWith(QStringLiteral("已停止·")),
             qPrintable(stopped.value("status").toString()));
    QVERIFY(stopped.value("exceededMetrics").toString().isEmpty());
    QVERIFY(!stopped.value("running").toBool());
    QVERIFY(stationCards().at(1).toMap().value("running").toBool());
    /* 两个工位的启动顺序不固定，按工位号取对应的子任务。 */
    QString stoppedSubTask;
    for (const auto &entry : started)
        if (entry.at(0).toInt() == 0)
            stoppedSubTask = entry.at(4).toString();
    QVERIFY(!stoppedSubTask.isEmpty());
    SubTaskHistoryRow row;
    QVERIFY(SubTaskRepo::findHistoryById(stoppedSubTask, &row));
    if (row.result != QStringLiteral("FAIL")) {
        for (const auto &entry : failures) qWarning() << "errorOccurred" << entry;
        for (const auto &entry : notes) qWarning() << "status" << entry;
        qWarning() << "result" << row.result << "sub" << row.subTaskId << "db" << Database::instance()->filePath();
    }
    QCOMPARE(row.result, QStringLiteral("FAIL"));  // 人工停止不会判为合格
    QVERIFY(row.finishedAt.isValid());

    /* 2) 再次停止剩余工位；全部结束后恢复可开始状态。 */
    QVERIFY(stopButton->isVisible());
    QVERIFY(QMetaObject::invokeMethod(stopButton, "clicked"));
    QTRY_VERIFY_WITH_TIMEOUT(page->property("stopDialogOpen").toBool(), 2000);
    QCOMPARE(page->property("stopSelectedSlots").toList(), QVariantList{1});
    QVERIFY(QMetaObject::invokeMethod(confirm, "clicked"));
    QTRY_VERIFY_WITH_TIMEOUT(finished.count() == 2, 10000);
    QTRY_VERIFY_WITH_TIMEOUT(!stopButton->isVisible(), 2000);
    QVERIFY(!workbench.isBusy());
    QTRY_VERIFY_WITH_TIMEOUT(second.phase() == SimBoard::Phase::Idle, 5000);
    QVERIFY(stationCards().at(1).toMap().value("status").toString().startsWith(QStringLiteral("已停止·")));
    first.close(); second.close();
}

void WorkbenchReportUiTest::mainTasksPaginateAndArchiveAutomatically()
{
    QTemporaryDir dir; QString error; QVERIFY(Schema::ensureInitialized(dir.filePath("grouped.db"),&error));
    QStringList batches,firstChildren;
    for(int batchIndex=0;batchIndex<3;++batchIndex) {
        CalibTask batch; batch.setRelayModel("DEMO"); batch.setOperatorName("tester"); batch.setCycleCount(10); batch.setStatus("COMPLETED");
        QVERIFY(CalibTaskRepo::insert(&batch)); batches.append(batch.id());
        for(int slot=0;slot<8;++slot) {
            SubTask task; task.setCalibTaskId(batch.id()); task.setSlot(slot); task.setRelaySn(QStringLiteral("SN-%1-%2").arg(batchIndex).arg(slot));
            task.setModelCodeSnapshot(slot%2 ? "MODEL-B" : "MODEL-A"); task.setTestCaseNameSnapshot("CASE"); task.setPlannedCycleCount(10);
            const auto id=SubTaskRepo::insert(&task); QVERIFY(!id.isEmpty());
            if(batchIndex==0) firstChildren.append(id);
            QVERIFY(SubTaskRepo::markFinished(id,slot==0 && batchIndex==0 ? "FAIL" : "PASS",slot==0 && batchIndex==0 ? 9 : 10,slot==0 && batchIndex==0 ? 1 : 0,0));
        }
        QVERIFY(CalibTaskRepo::refreshSummary(batch.id()));
    }
    HistoryService service; HistoryQuery query; query.pageSize=1;
    QCOMPARE(service.totalCount(query,true),3); QCOMPARE(service.totalCount(query),24);
    const auto first=service.search(query,true); QCOMPARE(first.size(),8);
    query.page=2; const auto second=service.search(query,true); QCOMPARE(second.size(),8); QVERIFY(first.first().calibTaskId!=second.first().calibTaskId);
    query.page=1; query.reportNo="SN-0-3"; QCOMPARE(service.totalCount(query,true),1); QCOMPARE(service.search(query,true).size(),8);
    query.reportNo.clear(); query.result="FAIL"; QCOMPARE(service.totalCount(query,true),1); QCOMPARE(service.search(query,true).size(),8);
    auto *settings=Settings::instance(); settings->setValue("archive/enabled",true); settings->setValue("archive/retainDays",1);
    settings->setValue("archive/directory",dir.filePath("archives")); settings->setValue("archive/backupDirectory",dir.filePath("backup"));
    QQuickView view; view.setResizeMode(QQuickView::SizeRootObjectToView); view.setInitialProperties({{"touchMode",true}});
    view.setSource(QUrl(QStringLiteral("qrc:/qml/HistoryReports.qml"))); QCOMPARE(view.status(),QQuickView::Ready); view.resize(1024,600); view.show();
    HistoryView history(&service,nullptr,nullptr,nullptr,view.rootObject()); QTest::qWait(100);
    auto *page=view.rootObject(); QVERIFY(page->property("batchMode").toBool()); QCOMPARE(page->property("totalCount").toInt(),3);
    const auto groups=page->property("batches").toList(); QCOMPARE(groups.size(),3);
    for(const auto &group:groups) QCOMPARE(group.toMap().value("children").toList().size(),8);
    QVERIFY(view.grabWindow().save(QDir(artifactFolder()).filePath("main-task-reports.png")));
    page->setProperty("reportFilter",QStringLiteral("SN-0-3")); history.reload(); QTest::qWait(30);
    QCOMPARE(page->property("totalCount").toInt(),1);
    std::function<QQuickItem*(QQuickItem*)> findExpand=[&](QQuickItem *item)->QQuickItem* {
        if(item->objectName()==QStringLiteral("expandBatchButton")) return item;
        for(auto *child:item->childItems()) if(auto *found=findExpand(child)) return found;
        return nullptr;
    };
    auto *expand=findExpand(page); QVERIFY(expand);
    QVERIFY(QMetaObject::invokeMethod(expand,"clicked")); QTest::qWait(50);
    QVERIFY(view.grabWindow().save(QDir(artifactFolder()).filePath("main-task-expanded.png")));
    MeasureRecord measurement; measurement.setSubTaskId(firstChildren.first()); measurement.setCycleNo(1);
    measurement.setItemBit(0); measurement.setItemName("power"); measurement.setUnit("W"); measurement.setValue(0.8); measurement.setValid(true);
    QVERIFY(MeasureRecordRepo::insert(&measurement));
    // 归档不需要点击：把一个结束批次移到保留期之前，直接调用定时器使用的同一槽。
    auto date=Database::instance()->prepare("UPDATE calib_task SET end_time=datetime('now','-40 days') WHERE calib_task_id=?");
    date.addBindValue(batches.first()); QVERIFY(date.exec());
    QFile occupied(dir.filePath("not-a-directory")); QVERIFY(occupied.open(QIODevice::WriteOnly)); occupied.close();
    settings->setValue("archive/backupDirectory",occupied.fileName());
    QVERIFY(QMetaObject::invokeMethod(&history,"scheduleArchive")); QTest::qWait(20);
    QVERIFY(ArchiveService::registeredPath(batches.first()).isEmpty());
    QCOMPARE(MeasureRecordRepo::findBySubTask(firstChildren.first()).size(),1);
    QVERIFY(page->property("archiveStatus").toString().contains(QStringLiteral("暂停")));
    settings->setValue("archive/backupDirectory",dir.filePath("backup"));
    QVERIFY(QMetaObject::invokeMethod(&history,"scheduleArchive"));
    QTRY_VERIFY_WITH_TIMEOUT(!ArchiveService::registeredPath(batches.first()).isEmpty(),10000);
    QTRY_VERIFY_WITH_TIMEOUT(!page->property("archiveBusy").toBool(),10000);
    const auto path=ArchiveService::registeredPath(batches.first()); QVERIFY(QFileInfo::exists(path));
    QVERIFY(QFileInfo::exists(dir.filePath("backup/batch-"+batches.first()+".db")));
    QCOMPARE(MeasureRecordRepo::findBySubTask(firstChildren.first()).size(),0);
    TaskMetricService archivedMetrics; TaskMetricSnapshot snapshot;
    QVERIFY(archivedMetrics.load(firstChildren.first(),&snapshot,&error)); QCOMPARE(snapshot.records.size(),1);
    QCOMPARE(service.totalCount(HistoryQuery{},true),3); QCOMPARE(service.search(HistoryQuery{},true).size(),24);
    for(const auto &id:firstChildren) { SubTaskHistoryRow row; QVERIFY(SubTaskRepo::findHistoryById(id,&row)); QVERIFY(row.archived); }
    settings->setValue("archive/enabled",false);
    const auto manualBatch = batches.at(1);
    QVERIFY(ArchiveService::registeredPath(manualBatch).isEmpty());
    QVERIFY(QMetaObject::invokeMethod(page, "batchArchiveRequested", Q_ARG(QString, manualBatch)));
    QCOMPARE(page->property("archivePreviewId").toString(), manualBatch);
    QVERIFY(page->property("archivePreviewFile").toString().endsWith("batch-" + manualBatch + ".db"));
    QVERIFY(page->property("archivePreviewTemporary").toBool());
    QVERIFY(QMetaObject::invokeMethod(page, "batchArchiveConfirmed", Q_ARG(QString, manualBatch)));
    QTRY_VERIFY_WITH_TIMEOUT(!page->property("archiveBusy").toBool(), 10000);
    const auto manualPath = ArchiveService::registeredPath(manualBatch);
    QVERIFY2(!manualPath.isEmpty(), qPrintable(page->property("feedback").toString()));
    QVERIFY(QFileInfo::exists(manualPath));
    QVERIFY(QFileInfo::exists(dir.filePath("backup/batch-" + manualBatch + ".db")));
    QVERIFY(QMetaObject::invokeMethod(page, "batchArchiveOpenRequested", Q_ARG(QString, manualBatch)));
    QTRY_COMPARE_WITH_TIMEOUT(page->property("archiveReports").toList().size(), 8, 10000);
    QCOMPARE(page->property("archivePath").toString(), manualPath);
}

void WorkbenchReportUiTest::sandboxLayoutMatrix()
{
    QFontDatabase::addApplicationFont(QStringLiteral("C:/Windows/Fonts/msyh.ttc"));
    QFontDatabase::addApplicationFont(QStringLiteral("C:/Windows/Fonts/msyhbd.ttc"));
    QFontDatabase::addApplicationFont(QStringLiteral("C:/Windows/Fonts/seguisym.ttf"));
    QGuiApplication::setFont(QFont(QStringLiteral("Microsoft YaHei"),9));
    QJsonArray evidence;
    const QList<QSize> sizes{{1024,600},{1280,800},{1366,768},{1920,1080}};
    for (bool dark : {true,false}) {
        QPalette palette;
        palette.setColor(QPalette::Window, QColor(dark?"#0d182c":"#eef3f9"));
        palette.setColor(QPalette::WindowText,QColor(dark?"#e9f2ff":"#172b45"));
        palette.setColor(QPalette::Text,palette.windowText().color());
        palette.setColor(QPalette::Highlight,QColor(dark?"#45d8f4":"#1467bf"));
        palette.setColor(QPalette::Mid,QColor(dark?"#36516e":"#b8c7d8"));
        QGuiApplication::setPalette(palette);
        for (const auto &size : sizes) for (bool single : {false,true}) {
            const bool touch = size.width()==1024 || size.width()==1280;
            QQuickView view; view.setResizeMode(QQuickView::SizeRootObjectToView);
            view.setInitialProperties({{"homeOpen",false},{"touchMode",touch},{"currentPage",0}});
            view.setSource(QUrl(QStringLiteral("qrc:/qml/MainPage.qml")));
            QCOMPARE(view.status(),QQuickView::Ready);
            view.resize(size); view.show(); QTest::qWait(150);
            auto *page = view.rootObject();
            auto *overview = page->findChild<QQuickItem *>("workstationOverview"); QVERIFY(overview);
            auto *toolbar = page->findChild<QQuickItem *>("workbenchToolbar"); QVERIFY(toolbar);
            const auto stations = demoStations();
            overview->setProperty("singleMode",single);
            overview->setProperty("stations",single?QVariantList{stations.first()}:stations);
            toolbar->setProperty("singleMode",single); toolbar->setProperty("stationSummary",stations);
            page->findChild<QQuickItem *>("workbenchPage")->setProperty("stationSummary",stations);
            auto *status = page->findChild<QQuickItem *>("mainStatus");
            status->setProperty("simulatedPower",true); status->setProperty("message",QStringLiteral("沙箱演示数据"));
            status->setProperty("clockText",QStringLiteral("2026-11-29 12:00:00"));
            page->findChild<QQuickItem *>("mainHeader")->setProperty("accountName",QStringLiteral("admin"));
            QTest::qWait(250);
            QJsonArray actions; int below = 0; double minimumTouchHeight = 10000;
            const QRectF viewport = overview->mapRectToItem(page,QRectF(0,0,overview->width(),overview->height()));
            QList<QQuickItem *> visualItems;
            std::function<void(QQuickItem *)> collect = [&](QQuickItem *item) {
                visualItems.append(item); for (auto *child : item->childItems()) collect(child);
            };
            collect(page);
            for (auto *item : visualItems) {
                if (!item->isVisible() || !item->inherits("QQuickAbstractButton")) continue;
                const auto text = item->property("text").toString();
                if (!(text==QStringLiteral("配置") || text==QStringLiteral("测量") || text==QStringLiteral("测量详情"))) continue;
                const auto r = item->mapRectToItem(page,QRectF(0,0,item->width(),item->height()));
                const bool clipped = r.top()<viewport.top()-1 || r.bottom()>viewport.bottom()+1;
                if (clipped) ++below;
                minimumTouchHeight = qMin(minimumTouchHeight,item->height());
                actions.append(QJsonObject{{"text",text},{"x",r.x()},{"y",r.y()},{"width",r.width()},{"height",r.height()},{"clipped",clipped}});
            }
            const auto key = QStringLiteral("%1-%2x%3-%4").arg(dark?"dark":"light").arg(size.width()).arg(size.height()).arg(single?"single":"eight");
            const auto file = QDir(artifactFolder()).filePath(key+".png");
            auto screenshot=view.grabWindow(); QVERIFY2(!screenshot.isNull(),qPrintable(key)); QVERIFY(screenshot.save(file));
            const double availableHeight=overview->property("availableHeight").toDouble();
            const double contentHeight=overview->property("contentHeight").toDouble();
            QJsonObject caseEvidence{{"case",key},{"touch",touch},{"columns",overview->property("columnCount").toInt()},
                {"viewportHeight",availableHeight},{"contentHeight",contentHeight},{"needsVerticalScroll",contentHeight>availableHeight+1},
                {"actionsClipped",below},{"minimumActionHeight",minimumTouchHeight},{"actions",actions}};
            if(key==QStringLiteral("dark-1280x800-eight")) {
                auto changed=stations;
                auto station=changed[0].toMap();station["completedRounds"]=137;station["progress"]=137;changed[0]=station;
                overview->setProperty("stations",changed);QTest::qWait(150);
                const auto after=view.grabWindow();caseEvidence.insert("frameChangedAfterModelUpdate",screenshot!=after);
                QVERIFY(after.save(QDir(artifactFolder()).filePath("dark-1280x800-eight-updated.png")));
            }

            if (!single) for (bool allOffline : {true, false}) {
                auto scenario = stations;
                for (int i = 0; i < scenario.size(); ++i) {
                    auto station = scenario[i].toMap();
                    if (allOffline || i >= 4) {
                        station["connected"] = false; station["recognized"] = false;
                        station["stateKey"] = "offline"; station["hasTask"] = false;
                        station["running"] = false; station["canConfigure"] = false;
                    } else if (i == 0) station["exceededMetrics"] = QStringLiteral("吸合时间超限");
                    scenario[i] = station;
                }
                overview->setProperty("stations", scenario);
                toolbar->setProperty("stationSummary", scenario);
                page->findChild<QQuickItem *>("workbenchPage")->setProperty("stationSummary", scenario);
                QTest::qWait(100);
                QCOMPARE(overview->property("columnCount").toInt(), 4);
                QVERIFY2(overview->property("contentHeight").toDouble() <= overview->property("availableHeight").toDouble() + 1,
                    qPrintable(QStringLiteral("%1 offline=%2 content=%3 viewport=%4").arg(key).arg(allOffline)
                        .arg(overview->property("contentHeight").toDouble()).arg(overview->property("availableHeight").toDouble())));
                visualItems.clear(); collect(page);
                for (auto *item : visualItems) {
                    if (!item->isVisible() || !item->inherits("QQuickAbstractButton")) continue;
                    const auto text = item->property("text").toString();
                    if (text != QStringLiteral("配置") && text != QStringLiteral("测量")) continue;
                    const auto rect = item->mapRectToItem(page, QRectF(0,0,item->width(),item->height()));
                    QVERIFY(viewport.contains(rect));
                    auto *body = item->parentItem()->parentItem();
                    const auto bodyRect = body->mapRectToItem(page, QRectF(0,0,body->width(),body->height()));
                    QVERIFY2(bodyRect.adjusted(-1,-1,1,1).contains(rect), qPrintable(QStringLiteral("%1 offline=%2 action=%3 rect=%4,%5,%6,%7 body=%8,%9,%10,%11").arg(key).arg(allOffline).arg(text).arg(rect.x()).arg(rect.y()).arg(rect.width()).arg(rect.height()).arg(bodyRect.x()).arg(bodyRect.y()).arg(bodyRect.width()).arg(bodyRect.height())));
                }
                QVERIFY(view.grabWindow().save(QDir(artifactFolder()).filePath(
                    key + (allOffline ? "-offline.png" : "-partial.png"))));
            }
            evidence.append(caseEvidence);
            QVERIFY2(below == 0, qPrintable(QStringLiteral("%1 clipped=%2 viewport=%3 content=%4").arg(key).arg(below).arg(availableHeight).arg(contentHeight)));
            QVERIFY2(contentHeight <= availableHeight + 1, qPrintable(key));
            if (touch) QVERIFY(minimumTouchHeight >= 44);
            if (!single) QCOMPARE(overview->property("columnCount").toInt(), 4);
        }
    }
    saveJson("layout-matrix.json",evidence);
}
void WorkbenchReportUiTest::sandboxProgressAndRefresh()
{
    QFontDatabase::addApplicationFont(QStringLiteral("C:/Windows/Fonts/msyh.ttc"));
    QGuiApplication::setFont(QFont(QStringLiteral("Microsoft YaHei"),9));
    QTemporaryDir directory; QVERIFY(directory.isValid()); QString error;
    QVERIFY2(Schema::ensureInitialized(directory.filePath("sandbox.db"),&error),qPrintable(error));
    CalibTask batch; batch.setRelayModel("sandbox"); batch.setOperatorName("demo"); batch.setCycleCount(1000); batch.setStatus("RUNNING");
    QVERIFY(CalibTaskRepo::insert(&batch));
    SubTask task; task.setCalibTaskId(batch.id()); task.setSlot(0); task.setPlannedCycleCount(1000);
    const auto id=SubTaskRepo::insert(&task); QVERIFY(!id.isEmpty());
    RelayMetricRule rule; rule.linkId=-1; rule.itemBit=0; rule.name=QStringLiteral("线圈功率");rule.unit="W";rule.channel=QStringLiteral("");rule.hasMax=true;rule.maxValue=1;
    RelayMetricRule timing;timing.linkId=-1;timing.itemBit=6;timing.name=QStringLiteral("吸合时间");timing.unit="ms";timing.channel=QStringLiteral("");
    QVERIFY(SubTaskMetricRuleRepo::insertRules(id,{rule,timing}));
    TaskMetricService serviceForEmpty;
    QList<MeasureRecord> records;
    for(int cycle=1;cycle<=12;++cycle){ MeasureRecord r;r.setSubTaskId(id);r.setCycleNo(cycle);r.setItemBit(0);r.setItemName(rule.name);r.setUnit("W");r.setValue(0.8);r.setValid(true);r.setOutcome(TestOutcome::Pass);records.append(r); }
    MeasureRecord referenceOnly;referenceOnly.setSubTaskId(id);referenceOnly.setCycleNo(12);referenceOnly.setItemBit(6);referenceOnly.setItemName(timing.name);referenceOnly.setChannel("G1");referenceOnly.setUnit("ms");referenceOnly.setValue(12);referenceOnly.setValid(true);referenceOnly.setOutcome(TestOutcome::Pass);records.append(referenceOnly);
    {
        TaskMetricDialog emptyDialog(&serviceForEmpty, id, true);
        QVERIFY(!emptyDialog.rootObject()->property("hasMeasurements").toBool());
    }
    QList<MeasureRecord *> pointers;for(auto &r:records)pointers.append(&r);QVERIFY(MeasureRecordRepo::insertBatch(pointers));
    TaskMetricService service;TaskMetricDialog dialog(&service,id,true);dialog.resize(1024,600);dialog.show();dialog.resize(1024,600);
    dialog.updateLiveState(6,4,12,12);QTest::qWait(600);
    auto *page=dialog.rootObject();QVERIFY(page);
    QJsonObject evidence{{"recordMaxCycle",12},{"storedCompleted",page->property("completedRounds").toInt()},
        {"planned",page->property("plannedRounds").toInt()},{"liveText",page->property("liveText").toString()},
        {"showEmptyMessage",page->property("showEmptyMessage").toBool()}};
    const auto beforeFrame=dialog.grabWindow();
    QVERIFY(beforeFrame.save(QDir(artifactFolder()).filePath("detail-live-progress.png")));
    // Runtime progress must survive a subsequent database refresh.
    QCOMPARE(page->property("completedRounds").toInt(),12);
    auto changed=records.last();changed.setCycleNo(13);QVERIFY(MeasureRecordRepo::insert(&changed));
    dialog.updateLiveState(6,4,13,13);QTest::qWait(600);
    QCOMPARE(page->property("completedRounds").toInt(),13);
    dialog.updateLiveState(6,4,11,11);
    QCOMPARE(page->property("liveText").toString(), QStringLiteral("执行中 · 第13轮"));
    QCOMPARE(page->property("completedRounds").toInt(),13);
    evidence.insert("nextStoredCompleted",page->property("completedRounds").toInt());
    evidence.insert("nextLiveText",page->property("liveText").toString());
    auto *model=page->property("roundModel").value<QObject *>();
    auto *rounds=qobject_cast<QAbstractItemModel *>(model);if(rounds)evidence.insert("modelRounds",rounds->rowCount());
    const auto listing = page->findChild<QQuickItem *>("metricRoundList");
    if(listing) {
        evidence.insert("listCount",listing->property("count").toInt());
        evidence.insert("contentY",listing->property("contentY").toDouble());
        evidence.insert("contentHeight",listing->property("contentHeight").toDouble());
        evidence.insert("listHeight",listing->height());
        evidence.insert("remainingToBottom",listing->property("contentHeight").toDouble()-listing->height()-listing->property("contentY").toDouble());
    }
    if(rounds) {
        const auto last=rounds->data(rounds->index(rounds->rowCount()-1,0),Qt::UserRole).toMap();
        for(const auto &value:last.value("records").toList()) {
            const auto row=value.toMap();
            if(row.value("itemBit").toInt()==6) evidence.insert("referenceOnlyMetric",QJsonObject::fromVariantMap(row));
        }
    }
    QList<QQuickItem *> visualItems;
    std::function<void(QQuickItem *)> collect = [&](QQuickItem *item){visualItems.append(item);for(auto *child:item->childItems())collect(child);};
    collect(page);
    bool waitingVisible=false;QJsonArray instantiated;
    for(auto *item:visualItems) {
        if(item->isVisible() && item->property("text").toString()==QStringLiteral("等待测量结果上报")) waitingVisible=true;
        if(item->property("roundData").isValid()) {
            const auto rect=item->mapRectToItem(page,QRectF(0,0,item->width(),item->height()));
            instantiated.append(QJsonObject{{"index",item->property("index").toInt()},{"y",rect.y()},{"height",rect.height()}});
        }
    }
    QVERIFY(!waitingVisible);
    QCOMPARE(evidence.value("referenceOnlyMetric").toObject().value("rule").toString(), QStringLiteral("≤ 10.000 ms"));
    evidence.insert("waitingNoticeVisibleWithData",waitingVisible);
    evidence.insert("offscreenFrameChangedAfterNewRound",beforeFrame!=dialog.grabWindow());
    evidence.insert("instantiatedRounds",instantiated);
    QVERIFY(dialog.grabWindow().save(QDir(artifactFolder()).filePath("detail-live-progress-13.png")));
    saveJson("progress-reproducer.json",evidence);
    QVERIFY(SubTaskRepo::markFinished(id, QStringLiteral("PASS"), 10, 0, 0));
    dialog.updateLiveState(9, 0, 13, 1000);
    QCOMPARE(page->property("completedRounds").toInt(), 10);
    QVERIFY(page->property("liveText").toString().isEmpty());
}

QTEST_MAIN(WorkbenchReportUiTest)
#include "workbench_report_ui_test.moc"
