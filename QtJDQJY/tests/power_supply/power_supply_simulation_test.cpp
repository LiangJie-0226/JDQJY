#include <QtTest>
#include "service/PowerSupplyService.h"
#include "util/Settings.h"
#include "util/SettingMeta.h"

class PowerSupplySimulationTest final : public QObject
{
    Q_OBJECT
private slots:
    void init() {
        auto *s = Settings::instance();
        s->setValue("power_supply/simulationEnabled", true);
        s->setValue("power_supply/simulationScenario", QStringLiteral("正常"));
        s->setValue("power_supply/simulationRiseMs", 160);
        s->setValue("power_supply/pollIntervalMs", 50);
        s->setValue("power_supply/stableSamples", 3);
        s->setValue("power_supply/readyTimeoutMs", 1000);
        s->setValue("power_supply/portName", QStringLiteral("COM_NOT_PRESENT_FOR_TEST"));
    }
    void defaultIsRealAndMissingPortStillFails() {
        bool found = false;
        for (const auto &meta : defaultSettingMetas()) if (meta.key == "power_supply/simulationEnabled") {
            found = true; QVERIFY(!meta.defaultValue.toBool());
        }
        QVERIFY(found);
        Settings::instance()->setValue("power_supply/simulationEnabled", false);
        PowerSupplyService power(0);
        QSignalSpy errors(&power, &PowerSupplyService::errorOccurred);
        QVERIFY(!power.simulationEnabled()); QVERIFY(!power.open()); QVERIFY(!errors.isEmpty());
    }
    void rampsAndUsesStableSamples() {
        PowerSupplyService power(0); QVERIFY(power.simulationEnabled());
        QSignalSpy ready(&power, &PowerSupplyService::voltageReady);
        QSignalSpy measured(&power, &PowerSupplyService::measuredVoltageChanged);
        QSignalSpy failed(&power, &PowerSupplyService::preparationFailed);
        QVERIFY(power.prepareVoltage(24)); QVERIFY(power.isOpen());
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 2000);
        QVERIFY(failed.isEmpty()); QVERIFY(measured.size() >= 3);
        bool intermediate = false;
        for (const auto &args : measured) if (args.at(0).toDouble() > 0 && args.at(0).toDouble() < 23.95) intermediate = true;
        QVERIFY(intermediate);
        for (int i = measured.size() - 3; i < measured.size(); ++i)
            QVERIFY(qAbs(measured.at(i).at(0).toDouble() - 24) <= 0.05);
        QCOMPARE(ready.first().at(0).toDouble(), 24.0);
        QVERIFY(power.disableOutput()); QCOMPARE(power.measuredVoltage(), 0.0);
    }
    void neverReadyTimesOut() {
        Settings::instance()->setValue("power_supply/simulationScenario", QStringLiteral("不到压"));
        Settings::instance()->setValue("power_supply/readyTimeoutMs", 250);
        PowerSupplyService power(0);
        QSignalSpy ready(&power, &PowerSupplyService::voltageReady);
        QSignalSpy failed(&power, &PowerSupplyService::preparationFailed);
        QVERIFY(power.prepareVoltage(24));
        QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 1000);
        QVERIFY(ready.isEmpty()); QVERIFY(failed.first().first().toString().contains(QStringLiteral("超时")));
        QVERIFY(power.disableOutput());
    }
    void disconnectFailsAndNeverSignalsReady() {
        Settings::instance()->setValue("power_supply/simulationScenario", QStringLiteral("通信中断"));
        PowerSupplyService power(0);
        QSignalSpy ready(&power, &PowerSupplyService::voltageReady);
        QSignalSpy failed(&power, &PowerSupplyService::preparationFailed);
        QSignalSpy errors(&power, &PowerSupplyService::errorOccurred);
        QVERIFY(power.prepareVoltage(24));
        QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 1000);
        QVERIFY(!errors.isEmpty()); QVERIFY(!power.isOpen()); QVERIFY(ready.isEmpty());
    }
    void cancelAndCloseDiscardDelayedPolls() {
        PowerSupplyService power(0);
        QSignalSpy ready(&power, &PowerSupplyService::voltageReady);
        QVERIFY(power.prepareVoltage(24)); power.close();
        QTest::qWait(350);
        QVERIFY(ready.isEmpty()); QVERIFY(!power.isOpen());
    }
    void modeCannotSwitchWhileOutputOn() {
        PowerSupplyService power(0);
        QSignalSpy ready(&power, &PowerSupplyService::voltageReady);
        QSignalSpy changed(&power, &PowerSupplyService::simulationModeChanged);
        QVERIFY(power.prepareVoltage(24));
        Settings::instance()->setValue("power_supply/simulationEnabled", false);
        power.reloadSettings(); QVERIFY(power.simulationEnabled());
        QTRY_COMPARE_WITH_TIMEOUT(ready.count(), 1, 2000);
        power.reloadSettings(); QVERIFY(power.simulationEnabled()); QVERIFY(changed.isEmpty());
        QVERIFY(power.disableOutput());
        QVERIFY(!power.simulationEnabled()); QCOMPARE(changed.count(), 1); QVERIFY(!power.isOpen());
    }
};
QTEST_GUILESS_MAIN(PowerSupplySimulationTest)
#include "power_supply_simulation_test.moc"
