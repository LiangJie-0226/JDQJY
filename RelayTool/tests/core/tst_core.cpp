#include <QtTest>
#include "AlarmEngine.h"
#include "WaveformView.h"

/** 其余核心算法：报警状态机 与 FFT。校准/统计/CSV导出已拆分至同目录三个独立测试。 */
class TestCore : public QObject {
    Q_OBJECT
private slots:
    void alarmEventKeepsMeasuredValueAndHistoricalThreshold() {
        AlarmEngine e; AlarmEngine::Config c;c.enable=true;c.low=-1;c.high=1;c.deadband=0.2;c.delayBlocks=1;
        e.setConfig(16,c);e.checkRange(16,0,2);
        auto event=e.events().first().toMap();QCOMPARE(event["value"].toDouble(),2.0);QCOMPARE(event["limit"].toDouble(),1.0);QCOMPARE(event["channel"].toInt(),16);
        e.checkRange(16,0,0.5);event=e.events().first().toMap();QCOMPARE(event["value"].toDouble(),0.5);QCOMPARE(event["limit"].toDouble(),0.8);
        c.high=5;e.setConfig(16,c);QCOMPARE(e.events().last().toMap()["limit"].toDouble(),1.0);
    }
    void invalidAlarmChannelReturnsSafeDefaults() { AlarmEngine e; QCOMPARE(e.config(32).low,-10.0); }
    void alarmLimitEditStartsNewDelay() {
        AlarmEngine e;AlarmEngine::Config c;c.enable=true;c.low=-1;c.high=1;c.delayBlocks=3;
        e.setConfig(0,c);e.checkRange(0,0,2);e.checkRange(0,0,2);QVERIFY(!e.isActive(0));
        c.high=10;e.setConfig(0,c);e.checkRange(0,0,11);QVERIFY(!e.isActive(0));
        e.checkRange(0,0,11);QVERIFY(!e.isActive(0));e.checkRange(0,0,11);QVERIFY(e.isActive(0));
    }
    void invalidAlarmLimitsAreRejected() {
        AlarmEngine e;AlarmEngine::Config c;c.enable=true;c.low=-1;c.high=1;c.delayBlocks=3;e.setConfig(0,c);
        c.deadband=2;e.setConfig(0,c);QCOMPARE(e.config(0).deadband,0.0);
        c.deadband=0;c.high=qInf();e.setConfig(0,c);QCOMPARE(e.config(0).high,1.0);
    }
    void alarmDelayAndDeadband() {
        AlarmEngine e;
        AlarmEngine::Config cfg;
        cfg.enable = true;
        cfg.low = -5;
        cfg.high = 5;
        cfg.deadband = 1.0;
        cfg.delayBlocks = 3;
        e.setConfig(0, cfg);
        e.checkRange(0, 0, 6);
        e.checkRange(0, 0, 7);
        QCOMPARE(e.isActive(0), false); // 连续2块未到延时
        e.checkRange(0, 0, 6);
        QCOMPARE(e.isActive(0), true);
        QCOMPARE(e.activeCount(), 1);
        e.checkRange(0, 0, 4.5); // 未进死区：保持
        QCOMPARE(e.isActive(0), true);
        e.checkRange(0, -4, 4); // 深入死区：恢复
        QCOMPARE(e.isActive(0), false);
        QCOMPARE(e.events().size(), 2);
    }

    void alarmDisabled() {
        AlarmEngine e;
        e.setConfig(7, AlarmEngine::Config{}); // enable=false
        for (int i = 0; i < 10; ++i) e.checkRange(7, 100, 200);
        QCOMPARE(e.isActive(7), false);
        QCOMPARE(e.events().size(), 0);
    }

    void fftSingleTone() {
        const int n = 1024;
        std::vector<double> re(n), im(n, 0.0);
        const double rate = 10240.0, fSig = 100.0; // bin=10Hz → k=10
        for (int i = 0; i < n; ++i) re[i] = std::sin(2 * M_PI * fSig * i / rate);
        WaveformView::fftRadix2(re.data(), im.data(), n);
        int kMax = 1;
        for (int k = 2; k < n / 2; ++k)
            if (std::hypot(re[k], im[k]) > std::hypot(re[kMax], im[kMax])) kMax = k;
        QCOMPARE(double(kMax) * rate / n, fSig);
    }
};

QTEST_MAIN(TestCore)
#include "tst_core.moc"
