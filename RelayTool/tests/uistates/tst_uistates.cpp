#include "ConfigPaths.h"
#include <QtTest>
#include <QTemporaryFile>
#include <QFile>
#include <QScopeGuard>
#include <QUuid>
#include "AcquisitionEngine.h"
class UiStates : public QObject {
    Q_OBJECT
private slots:
    void synchronousRestartRemainsSingleSessionAtATime() {
        AcquisitionEngine e;int completed=0;QVector<quint64> totals;
        QObject::connect(&e,&AcquisitionEngine::blockReady,&e,[&]{e.stopSampling();},Qt::DirectConnection);
        QObject::connect(&e,&AcquisitionEngine::samplingStopped,&e,[&](quint64 total,const QString& error){
            totals.append(total);if(error.isEmpty() && ++completed<20) e.startSampling("demo",10240,3,0,256,50,false,true);
        },Qt::DirectConnection);
        e.startSampling("demo",10240,3,0,256,50,false,true);QTRY_COMPARE_WITH_TIMEOUT(completed,20,5000);
        QCOMPARE(totals.size(),20);for(auto total:totals) QCOMPARE(total,quint64(256));QCOMPARE(e.state(),QString("idle"));
    }
    void synchronousStopReportsTheAlreadyDeliveredBlock() {
        AcquisitionEngine e;QSignalSpy stopped(&e,&AcquisitionEngine::samplingStopped);
        QObject::connect(&e,&AcquisitionEngine::blockReady,&e,[&]{e.stopSampling();},Qt::DirectConnection);
        e.startSampling("demo",10240,3,0,256,50,false,true);QTRY_COMPARE(stopped.size(),1);
        QCOMPARE(stopped[0][0].toULongLong(),qulonglong(256));QCOMPARE(e.totalPoints(),quint64(256));
        QCOMPARE(e.state(),QString("idle"));
    }
    void replayRejectsInfiniteInferredRate() {
        QTemporaryFile file(QCoreApplication::applicationDirPath()+"/invalid-rate-XXXXXX.csv");QVERIFY(file.open());
        file.write("Index,Time_s,AI00\n0,0,1\n1,1e-310,2\n");file.flush();
        AcquisitionEngine e;QSignalSpy done(&e,&AcquisitionEngine::replayFinished),blocks(&e,&AcquisitionEngine::blockReady);
        e.replayCsv(QUrl::fromLocalFile(file.fileName()));QTRY_COMPARE(done.size(),1);
        QVERIFY(!done[0][0].toString().isEmpty());QCOMPARE(blocks.size(),0);
    }
    void replayRateSurvivesSixDecimalCsvTimestamps() {
        QTemporaryFile file(QCoreApplication::applicationDirPath()+"/rounded-replay-XXXXXX.csv");QVERIFY(file.open());
        file.write("Index,Time_s,AI00\n");
        for(int i=0;i<=1024;++i) file.write(QByteArray::number(i)+","+QByteArray::number(i/10240.0,'f',6)+",1\n");
        file.flush();AcquisitionEngine e;QSignalSpy blocks(&e,&AcquisitionEngine::blockReady),done(&e,&AcquisitionEngine::replayFinished);
        e.replayCsv(QUrl::fromLocalFile(file.fileName()));QTRY_COMPARE(done.size(),1);QCOMPARE(done[0][0].toString(),QString());
        QVERIFY(!blocks.isEmpty());QVERIFY2(std::abs(blocks[0][1].toDouble()-10240)<0.1,qPrintable(QString::number(blocks[0][1].toDouble(),'f',6)));
    }
    void legacyConfigMigrationPreservesDataFile() {
        const QString name="migration-"+QUuid::createUuid().toString(QUuid::Id128)+".ini";
        const QString legacy=QCoreApplication::applicationDirPath()+"/"+name;
        const QString target=QCoreApplication::applicationDirPath()+"/data/"+name;
        const auto cleanup=qScopeGuard([&] { QFile::remove(legacy); QFile::remove(target); });
        QFile old(legacy); QVERIFY(old.open(QIODevice::WriteOnly)); old.write("legacy"); old.close();
        QCOMPARE(ConfigPaths::filePath(name),target);
        QFile migrated(target); QVERIFY(migrated.open(QIODevice::ReadOnly)); QCOMPARE(migrated.readAll(),QByteArray("legacy")); migrated.close();
        QVERIFY(migrated.open(QIODevice::WriteOnly|QIODevice::Truncate)); migrated.write("user settings"); migrated.close();
        QCOMPARE(ConfigPaths::filePath(name),target);
        QVERIFY(migrated.open(QIODevice::ReadOnly)); QCOMPARE(migrated.readAll(),QByteArray("user settings"));
        QVERIFY(QFile::exists(legacy));
    }
    void initTestCase() { qRegisterMetaType<QVector<double>>(); }
    void replayPreservesChannelNumbersAndRate() {
        QTemporaryFile file(QCoreApplication::applicationDirPath()+"/replay-XXXXXX.csv");
        QVERIFY(file.open()); file.write("Index,Time_s,AI11_A,AI03_V\n100,1.0,7,4\n101,1.01,8,5\n"); file.flush();
        AcquisitionEngine e;
        QSignalSpy blocks(&e,&AcquisitionEngine::blockReady), done(&e,&AcquisitionEngine::replayFinished);
        e.replayCsv(QUrl::fromLocalFile(file.fileName()));
        QTRY_COMPARE(done.count(),1); QCOMPARE(done[0][0].toString(),QString());
        QCOMPARE(blocks.count(),1); QCOMPARE(blocks[0][1].toDouble(),100.0);
        const auto values=qvariant_cast<QVector<double>>(blocks[0][2]);
        QCOMPARE(values.size(),64); QCOMPARE(values[11],7.0); QCOMPARE(values[3],4.0); QVERIFY(std::isnan(values[0]));
        QCOMPARE(e.replayChannels(),QVariantList({11,3})); QVERIFY(e.replayCalibrated());
    }

    void configurableTitleSurvivesSaving() {
        const QString path=ConfigPaths::filePath(QStringLiteral("config.ini"));
        QFile f(path); const bool existed=f.exists(); QByteArray original;
        if (existed) { QVERIFY(f.open(QIODevice::ReadOnly)); original=f.readAll(); f.close(); }
        const auto restore=qScopeGuard([&] { if(existed) { if(f.open(QIODevice::WriteOnly|QIODevice::Truncate)) { f.write(original); f.close(); } } else QFile::remove(path); });
        QVERIFY(f.open(QIODevice::WriteOnly|QIODevice::Truncate));
        f.write("AppTitle=Custom DAQ 2026\nDeviceAlias=demo\n"); f.close();
        AcquisitionEngine e;
        QCOMPARE(e.appTitle(),QString("Custom DAQ 2026"));
        QVERIFY(e.saveConfig("demo",10240,3,0,1024,100));
        QCOMPARE(DataCollectConfig::load().appTitle,QString("Custom DAQ 2026"));
        QVERIFY(f.open(QIODevice::WriteOnly|QIODevice::Truncate)); f.write("DeviceAlias=demo\n"); f.close();
        QCOMPARE(DataCollectConfig::load().appTitle,QStringLiteral("RelayTool"));
    }

    void replayFailureUnlocks() {
        AcquisitionEngine e;
        QSignalSpy done(&e, &AcquisitionEngine::replayFinished);
        e.replayCsv(QUrl::fromLocalFile("missing-ui-state-test.csv"));
        QCOMPARE(e.state(), QString("replaying"));
        e.startSampling("demo", 10240, 3, 0, 256, 50, false, true);
        QCOMPARE(e.state(), QString("replaying"));
        QTRY_COMPARE(done.count(), 1);
        QTRY_COMPARE(e.state(), QString("idle"));
        QVERIFY(!done.at(0).at(0).toString().isEmpty());
    }
    void replayStopAndShutdown() {
        QTemporaryFile csv;
        QVERIFY(csv.open());
        csv.write("Index,Time_s,AI00\n");
        for (int i=0; i<100000; ++i)
            csv.write(QByteArray::number(i)+","+QByteArray::number(i/10240.0,'f',8)+",1\n");
        csv.flush();
        AcquisitionEngine e;
        e.replayCsv(QUrl::fromLocalFile(csv.fileName()));
        QCOMPARE(e.state(), QString("replaying"));
        e.stopReplay();
        QCOMPARE(e.state(), QString("stopping"));
        QVERIFY(e.shutdown());
        QTRY_COMPARE(e.state(), QString("idle"));
    }
    void recordingFailureStopsAndAllowsRestart() {
        AcquisitionEngine e;
        QSignalSpy errors(&e,&AcquisitionEngine::errorOccurred);
        e.startSampling("demo",10240,3,0,256,50,false,true);
        QCOMPARE(e.state(),QString("collecting"));
        e.recordingFailed(QStringLiteral("injected disk failure"));
        QTRY_COMPARE(e.state(),QString("idle"));
        QVERIFY(errors.count()>0);
        e.startSampling("demo",10240,3,0,256,50,false,true);
        QCOMPARE(e.state(),QString("collecting"));
        e.stopSampling();
        QTRY_COMPARE(e.state(),QString("idle"));
    }
    void stoppedPointsRetained() {
        AcquisitionEngine e;
        QSignalSpy blocks(&e, &AcquisitionEngine::blockReady);
        e.startSampling("demo", 10240, 3, 0, 256, 50, false, true);
        QTRY_VERIFY(blocks.count() > 0);
        e.stopSampling();
        QTRY_COMPARE(e.state(), QString("idle"));
        QVERIFY(e.totalPoints() > 0);
    }
};
QTEST_GUILESS_MAIN(UiStates)
#include "tst_uistates.moc"
