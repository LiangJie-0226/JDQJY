#include <QtTest>
#include <QTemporaryDir>
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSqlQuery>
#include "util/SettingsValidation.h"
#include "util/Settings.h"
#include "persist/Database.h"
#include "persist/Schema.h"
#include "persist/Repository/SystemConfigRepo.h"
class SettingsValidationTest : public QObject {
    Q_OBJECT
    QTemporaryDir temp;
private slots:
    void initTestCase() { QString error; QVERIFY(temp.isValid()); QVERIFY2(Schema::ensureInitialized(temp.filePath("test.db"),&error),qPrintable(error)); }
    void rejectsInvalidInput_data() {
        QTest::addColumn<QString>("key"); QTest::addColumn<QVariant>("value");
        QTest::newRow("port-zero") << QString("device/port") << QVariant(0);
        QTest::newRow("port-fraction") << QString("device/port") << QVariant(100.5);
        QTest::newRow("port-overflow") << QString("device/port") << QVariant("9999999999999999999");
        QTest::newRow("not-number") << QString("power_supply/voltageToleranceV") << QVariant("NaN");
        QTest::newRow("invalid-theme") << QString("system_config/theme") << QVariant("old");
        QTest::newRow("invalid-boolean") << QString("archive/enabled") << QVariant("yesplease");
        QTest::newRow("unknown-key") << QString("unrecognized/key") << QVariant(1);
        QTest::newRow("empty-db") << QString("dbPath") << QVariant("");
        QTest::newRow("relative-db") << QString("dbPath") << QVariant("relative.db");
    }
    void rejectsInvalidInput() {
        QFETCH(QString,key); QFETCH(QVariant,value); QVariantMap output{{"sentinel",1}}; QString error;
        QVERIFY(!SettingsValidation::normalize({{key,value}},{},&output,&error));
        QVERIFY(!error.isEmpty()); QCOMPARE(output.value("sentinel").toInt(),1);
    }
    void normalizesBooleanAndWhitespace() {
        QVariantMap normalized; QString error;
        QVERIFY(SettingsValidation::normalize({{"archive/enabled","false"},{"power_supply/portName"," COM12 "}},{},&normalized,&error));
        QCOMPARE(normalized.value("archive/enabled").toBool(),false);
        QCOMPARE(normalized.value("power_supply/portName").toString(),QString("COM12"));
    }
    void validatesPowerAsMergedGroup() {
        QVariantMap current{{"power_supply/pollIntervalMs",500},{"power_supply/stableSamples",3},{"power_supply/readyTimeoutMs",1000}};
        QVariantMap normalized; QString error;
        QVERIFY(!SettingsValidation::normalize({{"power_supply/stableSamples",2}},current,&normalized,&error));
        QVERIFY(SettingsValidation::normalize({{"power_supply/readyTimeoutMs",2000}},current,&normalized,&error));
        QVERIFY(!SettingsValidation::normalize({{"power_supply/portName"," "}},{},&normalized,&error));
        QVERIFY(SettingsValidation::normalize({{"power_supply/simulationEnabled",true},{"power_supply/portName",""}},{},&normalized,&error));
        QVERIFY(SettingsValidation::normalize({{"power_supply/simulationScenario","不到压"}},{},&normalized,&error));
    }
    void validatesIndependentArchive() {
        QString error; QVariantMap normalized;
        const auto archive=temp.filePath("archive"), backup=temp.filePath("backup");
        QVariantMap values{{"archive/enabled",true},{"archive/directory",archive},{"archive/backupDirectory",backup}};
        QVERIFY(SettingsValidation::normalize(values,{},&normalized,&error));
        values["archive/backupDirectory"]=archive+"/nested";
        QVERIFY(!SettingsValidation::normalize(values,{},&normalized,&error));
        values["archive/backupDirectory"]=archive+"/../archive";
        QVERIFY(!SettingsValidation::normalize(values,{},&normalized,&error));
        values["archive/backupDirectory"]="";
        QVERIFY(!SettingsValidation::normalize(values,{},&normalized,&error));
        values["archive/enabled"]=false;
        QVERIFY(SettingsValidation::normalize(values,{},&normalized,&error));
    }
    void rejectsWrongPathType() {
        QFile file(temp.filePath("existing.db")); QVERIFY(file.open(QIODevice::WriteOnly)); file.close();
        QVariantMap normalized; QString error;
        QVERIFY(!SettingsValidation::normalize({{"dbPath",temp.path()}},{},&normalized,&error));
        QVERIFY(!SettingsValidation::normalize({{"system_config/report_output_dir",file.fileName()}},{},&normalized,&error));
    }
    void reportsIniWriteFailure() {
        if(qEnvironmentVariableIsSet("SETTINGS_FAILURE_CHILD")) {
            QString error;
            const auto old=SystemConfigRepo::instance()->value("theme");
            QVERIFY(!Settings::instance()->saveChanges({{"device/port",6500},{"system_config/theme","light"}},&error));
            QVERIFY(!error.isEmpty()); QCOMPARE(SystemConfigRepo::instance()->value("theme"),old);
            return;
        }
        QTemporaryDir child; QVERIFY(child.isValid());
        const auto exe=QDir(child.path()).filePath(QFileInfo(QCoreApplication::applicationFilePath()).fileName());
        QVERIFY(QFile::copy(QCoreApplication::applicationFilePath(),exe));
        // 以目录占住INI文件名，可靠触发写入失败，不依赖管理员权限下的只读位。
        QVERIFY(QDir().mkpath(child.path()+"/config/settings.ini"));
        QProcess process; auto environment=QProcessEnvironment::systemEnvironment();
        environment.insert("SETTINGS_FAILURE_CHILD","1");
        // 子进程副本要用自己的 <exe>/config/settings.ini，才能用目录占位触发写入失败；
        // 运行器为隔离测试而设置的配置文件路径不能带给它。
        environment.remove("RELAY_SETTINGS_FILE"); process.setProcessEnvironment(environment);
        process.start(exe,{"reportsIniWriteFailure"}); QVERIFY(process.waitForFinished(30000));
        QCOMPARE(process.exitStatus(),QProcess::NormalExit);
        QVERIFY2(process.exitCode()==0,process.readAllStandardOutput().constData());
    }
    void savesAndRollsBackDbFailure() {
        auto *settings=Settings::instance(); QString error;
        QVERIFY2(settings->saveChanges({{"device/port",6100},{"system_config/theme","light"}},&error),qPrintable(error));
        QCOMPARE(settings->devicePort(),6100);
        QCOMPARE(SystemConfigRepo::instance()->value("theme"),QString("light"));
        // 非法组合不产生部分INI更新。
        QVERIFY(!settings->saveChanges({{"device/port",6200},{"power_supply/stableSamples",20},{"power_supply/readyTimeoutMs",1000}},&error));
        QCOMPARE(settings->devicePort(),6100);
        auto db=Database::instance();
        auto trigger=db->exec("CREATE TRIGGER reject_setting BEFORE UPDATE ON system_config WHEN NEW.key='theme' BEGIN SELECT RAISE(ABORT,'test failure'); END");
        QVERIFY(!trigger.lastError().isValid());
        const auto oldOutput=SystemConfigRepo::instance()->value("report_output_dir");
        QVERIFY(!settings->saveChanges({{"device/port",6300},{"system_config/report_output_dir",temp.filePath("reports")},{"system_config/theme","dark_industrial"}},&error));
        QCOMPARE(SystemConfigRepo::instance()->value("report_output_dir"),oldOutput);
        QCOMPARE(settings->devicePort(),6100); QCOMPARE(settings->theme(),QString("light"));
        QCOMPARE(SystemConfigRepo::instance()->value("theme"),QString("light"));
        db->exec("DROP TRIGGER reject_setting");
        QVERIFY2(settings->saveChanges({{"device/port",6400},{"system_config/theme","dark_industrial"}},&error),qPrintable(error));
        QCOMPARE(settings->devicePort(),6400);
    }
    // INI 里残留的 @Invalid()（测试还原设置时误写）会让默认值失效并被读成 0：按“未设置”处理。
    void invalidStoredValueFallsBackToDefault() {
        auto *settings=Settings::instance(); const QString key=QStringLiteral("power_supply/pollIntervalMs");
        const QVariant before=settings->value(key);
        settings->setValue(key,QVariant());
        QCOMPARE(settings->powerSupplyPollIntervalMs(),200);
        settings->remove(key);
        QVERIFY(!settings->value(key).isValid());
        QCOMPARE(settings->powerSupplyPollIntervalMs(),200);
        if(before.isValid()) settings->setValue(key,before);
    }
};
QTEST_GUILESS_MAIN(SettingsValidationTest)
#include "settings_validation_test.moc"
