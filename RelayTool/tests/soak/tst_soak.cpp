#include <QtTest>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QFontDatabase>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QScopeGuard>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QJsonArray>
#ifdef Q_OS_WIN
#include <windows.h>
#include <psapi.h>
#endif
#include "DeviceController.h"
#include "WaveformView.h"

class Soak : public QObject {
 Q_OBJECT
private slots:
 void minuteOfLiveDualRecordingAndViewChanges() {
  const int seconds=qBound(10,qEnvironmentVariableIntValue("DSAS_SOAK_SECONDS")>0?qEnvironmentVariableIntValue("DSAS_SOAK_SECONDS"):60,1800);
  const bool recording=qEnvironmentVariable("DSAS_SOAK_RECORD")!="0";
  DeviceController ctrl;
  const bool dark=ctrl.themeDark();const auto density=ctrl.uiDensity();const int format=ctrl.recordFormat();
  const auto restore=qScopeGuard([&]{ctrl.shutdown();ctrl.setThemeDark(dark);ctrl.setUiDensity(density);ctrl.setRecordFormat(format);});
  ctrl.setUiDensity("desktop");ctrl.setRecordFormat(2);
  QQmlApplicationEngine engine;engine.rootContext()->setContextProperty("ctrl",&ctrl);
  QSignalSpy warnings(&engine,&QQmlEngine::warnings);
  engine.load(QUrl("qrc:/qml/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
  auto window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);window->resize(1024,600);
  auto page=window->findChild<QObject*>("analogPage");auto stack=window->findChild<QObject*>("pageStack");auto wave=window->findChild<WaveformView*>("waveform");QVERIFY(page&&stack&&wave);
  for(int channel:{1,2,3,16,17,18,19}) {
   QVariant accepted;QVERIFY(QMetaObject::invokeMethod(page,"toggleChannel",Q_RETURN_ARG(QVariant,accepted),Q_ARG(QVariant,QVariant(channel)),Q_ARG(QVariant,QVariant(true))));QVERIFY(accepted.toBool());
  }
  QObject::connect(&ctrl,&DeviceController::blockReady,wave,&WaveformView::appendBlock);
  QSignalSpy failures(&ctrl,&DeviceController::errorOccurred),done(&ctrl,&DeviceController::samplingStopped),opened(&ctrl,&DeviceController::csvFileOpened);
  int blockCount=0;QObject::connect(&ctrl,&DeviceController::blockReady,&ctrl,[&]{++blockCount;});
  QJsonArray memorySamples; qint64 nextMemorySample=0;
  const auto cleanup=qScopeGuard([&]{ctrl.shutdown();QCoreApplication::sendPostedEvents();for(const auto& event:opened) QFile::remove(event[0].toString());});
  QElapsedTimer elapsed,heartbeatGap;elapsed.start();heartbeatGap.start();
  QTimer heartbeat;heartbeat.setInterval(100);int beats=0; qint64 maxGap=0;
  QObject::connect(&heartbeat,&QTimer::timeout,&ctrl,[&]{maxGap=std::max(maxGap,heartbeatGap.restart());++beats;});heartbeat.start();
  ctrl.startSampling("demo",2048,3,seconds,256,50,recording,true);QCOMPARE(ctrl.state(),QString("collecting"));
  int previousPhase=-1;
  while(ctrl.state()!="idle" && elapsed.elapsed()<seconds*1200+25000) {
   const int phase=int(elapsed.elapsed()/4000)%8;
   if(phase!=previousPhase) {
    previousPhase=phase;wave->setFrozen(false);wave->setCursorsVisible(false);wave->setTrendMode(false);wave->setSpectrumMode(false);
    ctrl.setThemeDark(phase%2);ctrl.setUiDensity(phase%2?"touch":"desktop");stack->setProperty("currentIndex",0);
    if(phase==1||phase==2||phase==3) {wave->setSpectrumWindow(phase==1?0:1);wave->setSpectrumMode(true);if(phase==3)wave->setFrozen(true);}
    if(phase==4)stack->setProperty("currentIndex",2);
    if(phase==5)wave->setTrendMode(true);
    if(phase==6)stack->setProperty("currentIndex",3);
    if(phase==7)stack->setProperty("currentIndex",1);
   }
   if(elapsed.elapsed()>=nextMemorySample) {
    nextMemorySample=elapsed.elapsed()+5000;
    qint64 privateBytes=0;
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS_EX memory{};
    if(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),sizeof(memory)))privateBytes=qint64(memory.PrivateUsage);
#endif
    memorySamples.append(QJsonObject{{"elapsedMs",elapsed.elapsed()},{"privateBytes",privateBytes}});
    QFile live(QCoreApplication::applicationDirPath()+"/soak-live.json");
    if(live.open(QIODevice::WriteOnly))live.write(QJsonDocument(QJsonObject{{"elapsedMs",elapsed.elapsed()},{"blocks",blockCount},{"maximumHeartbeatGapMs",maxGap},{"memorySamples",memorySamples}}).toJson());
   }
   QTest::qWait(50);
  }
  heartbeat.stop();QCOMPARE(ctrl.state(),QString("idle"));QCOMPARE(done.size(),1);QCOMPARE(done[0][1].toString(),QString());
  QCOMPARE(failures.size(),0);QCOMPARE(warnings.size(),0);QCOMPARE(ctrl.totalPoints(),quint64(seconds)*2048);QCOMPARE(blockCount,seconds*8);
  QVERIFY2(maxGap<3000,"GUI event loop blocked for over three seconds");QVERIFY(beats>seconds*4);
  QCoreApplication::sendPostedEvents();QCOMPARE(opened.size(),recording?2*((seconds+4)/5):0);
  qint64 csvRows=0,binRows=0;
  for(const auto& event:opened) {
   QFile file(event[0].toString());QVERIFY(file.open(QIODevice::ReadOnly));
   if(file.fileName().endsWith(".csv")) csvRows+=file.readAll().count('\n')-1;
   else {QVERIFY((file.size()-28)%(32*4)==0);binRows+=(file.size()-28)/(32*4);}
  }
  QCOMPARE(csvRows,recording?qint64(seconds)*2048:0);QCOMPARE(binRows,recording?qint64(seconds)*2048:0);
  QFile report(QCoreApplication::applicationDirPath()+"/soak-metrics.json");QVERIFY(report.open(QIODevice::WriteOnly));
  report.write(QJsonDocument(QJsonObject{{"elapsedMs",elapsed.elapsed()},{"heartbeatCount",beats},{"maximumHeartbeatGapMs",maxGap},{"blocks",blockCount},{"csvSamplesPerChannel",csvRows},{"binarySamplesPerChannel",binRows},{"qmlWarnings",warnings.size()},{"durationSeconds",seconds},{"recording",recording},{"memorySamples",memorySamples}}).toJson());
 }
};
int main(int argc,char**argv) {
 QGuiApplication app(argc,argv);QSettings::setDefaultFormat(QSettings::IniFormat);QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,QCoreApplication::applicationDirPath()+"/settings");QFontDatabase::addApplicationFont("C:/Windows/Fonts/msyh.ttc");QQuickStyle::setStyle("Fusion");
 qRegisterMetaType<QVector<double>>();qmlRegisterType<WaveformView>("JY5323",1,0,"WaveformView");Soak test;return QTest::qExec(&test,argc,argv);
}
#include "tst_soak.moc"
