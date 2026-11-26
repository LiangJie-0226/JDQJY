#include "ConfigPaths.h"
#include <QtTest>
#include "ChannelCalibration.h"

/** 通道校准单元测试：命名/设置复位/ini持久化/两点公式/非法k拒绝。 */
class TestCalibration : public QObject {
    Q_OBJECT
private slots:
    void invalidResetDoesNotClearAllChannels() { ChannelCalibration c; c.set(0,2,3); c.reset(-2); QCOMPARE(c.k(0),2.0); }
    void invalidCalibrationChannelReturnsSafeDefaults() { ChannelCalibration c; c.reset(); QCOMPARE(c.k(32),1.0); QCOMPARE(c.b(32),0.0); }
    void reloadCanRestoreZeroOffset() {
        const auto path=ConfigPaths::filePath("calibration.ini");QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly|QIODevice::Truncate));file.write("K00=1\nB00=0\n");file.close();
        ChannelCalibration c;c.set(0,2,3);QVERIFY(c.load());QCOMPARE(c.k(0),1.0);QCOMPARE(c.b(0),0.0);
        QFile::remove(path);
    }
    void tinyCalibrationValuesSurviveSaving() {
        const auto path=ConfigPaths::filePath("calibration.ini");QFile::remove(path);
        ChannelCalibration c;c.set(0,1e-10,1e-9);QVERIFY(c.save());ChannelCalibration restored;
        QVERIFY(std::abs(restored.k(0)-1e-10)<1e-20);QVERIFY(std::abs(restored.b(0)-1e-9)<1e-19);
        QFile::remove(path);
    }
    void channelName() {
        QCOMPARE(ChannelCalibration::channelName(0), QStringLiteral("电压1(AI00)"));
        QCOMPARE(ChannelCalibration::channelName(15), QStringLiteral("电压16(AI15)"));
        QCOMPARE(ChannelCalibration::channelName(16), QStringLiteral("电流1(AI16)"));
        QCOMPARE(ChannelCalibration::channelName(31), QStringLiteral("电流16(AI31)"));
        QCOMPARE(ChannelCalibration::unitOf(5), QStringLiteral("V"));
        QCOMPARE(ChannelCalibration::unitOf(20), QStringLiteral("A"));
    }

    void setResetAndSignal() {
        ChannelCalibration c;
        QSignalSpy spy(&c, &ChannelCalibration::calibrationChanged);
        c.set(3, 2.5, -0.5);
        QCOMPARE(c.k(3), 2.5);
        QCOMPARE(c.b(3), -0.5);
        c.set(3, 2.5, -0.5); // 相同值不重发信号
        QCOMPARE(spy.count(), 1);
        c.reset(3);
        QCOMPARE(c.k(3), 1.0);
        QCOMPARE(c.b(3), 0.0);
        QCOMPARE(spy.count(), 2);
        c.reset(-1); // 全部复位只发一次
        QCOMPARE(spy.count(), 3);
    }

    void persistRoundtrip() {
        const QString ini = ConfigPaths::filePath(QStringLiteral("calibration.ini"));
        QFile::remove(ini);
        {
            ChannelCalibration c;
            c.set(0, 1.25, 0.5);
            c.set(16, 10.0, -0.1);
            QVERIFY(c.save());
        }
        {
            ChannelCalibration c2; // 构造即加载
            QCOMPARE(c2.k(0), 1.25);
            QCOMPARE(c2.b(0), 0.5);
            QCOMPARE(c2.k(16), 10.0);
            QCOMPARE(c2.b(16), -0.1);
            QCOMPARE(c2.k(5), 1.0); // 未设置的用默认
        }
        QFile::remove(ini);
    }

    void twoPointMath() { // 与两点校准向导同式
        const double s1 = -10, r1 = -8, s2 = 10, r2 = 9;
        const double k = (s2 - s1) / (r2 - r1);
        const double b = s1 - k * r1;
        QCOMPARE(k, 20.0 / 17.0);
        QVERIFY(qAbs(k * r1 + b - s1) < 1e-9);
        QVERIFY(qAbs(k * r2 + b - s2) < 1e-9);
    }

    void loadRejectsInvalidK() { // k<=0 拒绝（保默认1），b与其余项不受影响
        const QString ini = ConfigPaths::filePath(QStringLiteral("calibration.ini"));
        QFile::remove(ini);
        QFile f(ini);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("[Calibration]\nK00=-2.0\nB00=0.5\nK01=0.0\nB01=0.25\nK02=3.0\nB02=-1.0\n");
        f.close();
        ChannelCalibration c;
        QCOMPARE(c.k(0), 1.0);
        QCOMPARE(c.b(0), 0.5);
        QCOMPARE(c.k(1), 1.0);
        QCOMPARE(c.b(1), 0.25);
        QCOMPARE(c.k(2), 3.0);
        QCOMPARE(c.b(2), -1.0);
        QFile::remove(ini);
    }
};

QTEST_MAIN(TestCalibration)
#include "tst_calibration.moc"
