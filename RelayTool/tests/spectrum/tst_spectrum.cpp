#include <QtTest>
#include <QGuiApplication>
#include <functional>
#include "WaveformView.h"

/** 频谱视图回归（测试计划 §4 R12 基线 / 缺陷 D03：FFT 点数=当前统计窗口、频谱X轴独立）。
 *
 * 覆盖：固定滑动窗 0.2s/1s/5s 的窗口点数与基波/Vrms/THD 精度、非2次幂窗口补零后的
 * 幅值恢复（4/N·|X| 归一化）、游标区间口径、可见窗口模式下 131072 点输入上限截断、
 * 方波 THD 理论对照。信号频率均按补零后频率网格对齐（k 为整数），排除峰值取整误差。
 */
class TestSpectrum : public QObject {
    Q_OBJECT

    // 生成一个 rows×32 的交错块，仅通道0有信号
    static QVector<double> block0(qint64 firstIndex, double rate, int rows,
                                 const std::function<double(double)>& gen) {
        QVector<double> v(size_t(rows) * 32, 0.0);
        for (int r = 0; r < rows; ++r)
            v[size_t(r) * 32 + 0] = gen((double(firstIndex) + r) / rate);
        return v;
    }

    // 以 1024 点/块喂入 seconds 秒信号（仅通道0），返回喂入总点数
    static qint64 feed(WaveformView* v, double rate, double seconds,
                       const std::function<double(double)>& gen) {
        const qint64 total = qint64(seconds * rate);
        qint64 first = 0;
        while (first < total) {
            const int rows = int(qMin<qint64>(1024, total - first));
            v->appendBlock(quint64(first), rate, block0(first, rate, rows, gen));
            first += rows;
        }
        return total;
    }

    WaveformView* makeView() {
        WaveformView* v = new WaveformView();
        v->setWidth(1000);
        v->setHeight(600);
        v->setChannelEnabled(0, true);
        v->setMainChannel(0);
        return v;
    }

    static bool closeTo(double actual, double expect, double tol) { return std::abs(actual - expect) <= tol; }

private slots:
    // 1s 窗 @10240S/s：N≈10240，100Hz 基波（k=160 对齐）Vrms=7.071
    void sine1sWindow() {
        WaveformView* v = makeView();
        v->setStatsWindow(1.0);
        feed(v, 10240.0, 5.0, [](double t) { return 10.0 * std::sin(2 * M_PI * 100.0 * t); });
        v->computeSpectrum();
        QVERIFY(v->spectrumN() >= 10240 && v->spectrumN() <= 10241);
        QVERIFY(closeTo(v->spectrumF0(), 100.0, 0.4));
        QVERIFY(closeTo(v->spectrumVrms(), 10.0 / M_SQRT2, 0.08));
        QVERIFY(v->spectrumThd() < 0.5);
        delete v;
    }

    // 0.2s 窗：N≈2048，窗口切换后点数随口径变化（R10 语义在频谱侧的对照）
    void window02s() {
        WaveformView* v = makeView();
        v->setStatsWindow(0.2);
        feed(v, 10240.0, 5.0, [](double t) { return 10.0 * std::sin(2 * M_PI * 100.0 * t); });
        v->computeSpectrum();
        QVERIFY(v->spectrumN() >= 2048 && v->spectrumN() <= 2049);
        QVERIFY(closeTo(v->spectrumF0(), 100.0, 1.0));
        QVERIFY(closeTo(v->spectrumVrms(), 10.0 / M_SQRT2, 0.08));
        delete v;
    }

    // 5s 窗：N≈51200，长窗频率分辨率更高
    void window5s() {
        WaveformView* v = makeView();
        v->setStatsWindow(5.0);
        feed(v, 10240.0, 12.0, [](double t) { return 10.0 * std::sin(2 * M_PI * 100.0 * t); });
        v->computeSpectrum();
        QVERIFY(v->spectrumN() >= 51200 && v->spectrumN() <= 51201);
        QVERIFY(closeTo(v->spectrumF0(), 100.0, 0.1));
        QVERIFY(closeTo(v->spectrumVrms(), 10.0 / M_SQRT2, 0.08));
        QVERIFY(v->spectrumThd() < 0.5);
        delete v;
    }

    // 非2次幂窗口（1000点）补零到1024：幅值恢复必须按实际点数归一（D03 修复核心）
    void nonPow2Amplitude() {
        WaveformView* v = makeView();
        v->setStatsWindow(1.0);
        feed(v, 1000.0, 3.0, [](double t) { return 7.0 * std::sin(2 * M_PI * 62.5 * t); });
        v->computeSpectrum();
        QVERIFY(v->spectrumN() >= 1000 && v->spectrumN() <= 1001);
        QCOMPARE(v->spectrumNfft(), 1024); // 1000→补零到1024
        QVERIFY(closeTo(v->spectrumF0(), 62.5, 0.5));
        QVERIFY(closeTo(v->spectrumVrms(), 7.0 / M_SQRT2, 0.1)); // 若误用nFft归一，此处读数偏低约2.4%
        delete v;
    }

    // 游标区间口径：默认游标位于视图 1/3 与 2/3，30s 窗即取中间 10s（@1024S/s ≈10240点）
    void cursorRegion() {
        WaveformView* v = makeView();
        v->setWindowSeconds(30.0);
        v->setStatsWindow(1.0);
        feed(v, 1024.0, 30.0, [](double t) { return 3.0 * std::sin(2 * M_PI * 25.0 * t); });
        v->setCursorsVisible(true);
        v->computeSpectrum();
        QVERIFY(v->spectrumN() >= 10238 && v->spectrumN() <= 10242);
        QVERIFY(closeTo(v->spectrumF0(), 25.0, 0.1));
        QVERIFY(closeTo(v->spectrumVrms(), 3.0 / M_SQRT2, 0.05));
        delete v;
    }

    // 可见窗口模式（statsWindow=0）：30s 可见窗 @10240S/s = 307200 点，截取上限 131072
    void visibleWindowCap() {
        WaveformView* v = makeView();
        v->setWindowSeconds(30.0);
        v->setStatsWindow(0.0); // 可见窗口口径
        feed(v, 10240.0, 60.0, [](double t) { return 10.0 * std::sin(2 * M_PI * 100.0 * t); });
        v->computeSpectrum();
        QCOMPARE(v->spectrumN(), 131072); // 超限截取最新一段
        QVERIFY(closeTo(v->spectrumF0(), 100.0, 0.4));
        QVERIFY(closeTo(v->spectrumVrms(), 10.0 / M_SQRT2, 0.1));
        delete v;
    }

    // 方波 ±5V/100Hz：THD 理论 ≈48%（谐波至H50），读数应在合理区间（H04 理论对照）
    void shortLowFrequencyWindowDoesNotReportFalseThd() {
        auto* v=makeView();v->setStatsWindow(1.0);
        feed(v,10240,3,[](double t){return 2+std::sin(2*M_PI*1.25*t);});v->computeSpectrum();
        QVERIFY(std::isnan(v->spectrumThd()));delete v;
    }
    void selectableWindowsPreserveAmplitude() {
        auto* v=makeView();v->setStatsWindow(1.0);
        feed(v,1024,3,[](double t){return 7*std::sin(2*M_PI*62.37*t);});
        QSignalSpy changed(v,&WaveformView::spectrumWindowChanged);
        v->setSpectrumWindow(1);QCOMPARE(changed.count(),1);v->computeSpectrum();
        QVERIFY(std::abs(v->spectrumVrms()-7/std::sqrt(2.0))<0.01);
        QVERIFY(std::abs(v->spectrumF0()-62.37)<0.5);QVERIFY(v->spectrumThd()<0.5);
        v->setSpectrumWindow(0);v->computeSpectrum();QVERIFY(std::abs(v->spectrumF0()-62.37)<0.05);
        v->setSpectrumWindow(99);QCOMPARE(v->spectrumWindow(),0);QCOMPARE(changed.count(),2);delete v;
    }
    void squareThd() {
        WaveformView* v = makeView();
        v->setStatsWindow(1.0);
        feed(v, 10240.0, 5.0, [](double t) { return std::sin(2 * M_PI * 100.0 * t) >= 0 ? 5.0 : -5.0; });
        v->computeSpectrum();
        QVERIFY(closeTo(v->spectrumF0(), 100.0, 0.4));
        QVERIFY(closeTo(v->spectrumVrms(), (4.0 / M_PI) * 5.0 / M_SQRT2, 0.1)); // 基波有效值：方波基波峰值=4/π·A
        QVERIFY(v->spectrumThd() > 35.0 && v->spectrumThd() < 58.0);
        QVERIFY(v->spectrumMaxHarmonic() == 50);
        delete v;
    }
};

int main(int argc, char* argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen"); // 无窗口环境运行（不渲染，仅数据链路）
    QGuiApplication app(argc, argv);
    TestSpectrum t;
    return QTest::qExec(&t, argc, argv);
}

#include "tst_spectrum.moc"
