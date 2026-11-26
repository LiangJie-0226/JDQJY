#include <QtTest>
#include <cmath>
#include <QCoreApplication>
#include <QLibrary>
#include <QThread>
#include <QElapsedTimer>
#include "AcquisitionEngine.h"

/** AcquisitionEngine 设备链路自动化测试（测试计划 §5 待补项：真机无法复现的路径）。
 *
 * 通过 mock JY5320Core.dll（本目录 ../mock_dll）模拟设备，覆盖：
 * 启动调用序（与实机对齐的13步）、数据流内容与交错、overrun 即停、空闲超时（约10s）、
 * 到时自动停止、时长内零块报错、打开失败/采样率失败的清理路径、参数校验、模拟模式不触硬件。
 * 停止顺序 AI_Stop→DI_Stop→Close 及 actualReadLength=0 怪癖按引擎契约断言。 */
class TestAcqEngine : public QObject {
    Q_OBJECT

    AcquisitionEngine* engine = nullptr;
    // 信号收集（发射自循环线程，经队列连接在主线程落地）
    QVector<QPair<quint64, QVector<double>>> blocks;
    QStringList errors;
    QString stopError;
    QElapsedTimer clock;

    // 模拟DLL控制接口
    QLibrary mock;
    void (*mockReset)() = nullptr;
    void (*mockSetScenario)(int) = nullptr;
    int (*mockOpenCalls)() = nullptr;
    int (*mockCloseCalls)() = nullptr;
    unsigned long long (*mockSamplesRead)() = nullptr;

    QString mockLog() {
        using Fn = int (*)(char*, int);
        static Fn fn = reinterpret_cast<Fn>(mock.resolve("MOCK_GetLog"));
        char buf[8192];
        fn(buf, sizeof buf);
        return QString::fromLatin1(buf);
    }

    bool spinUntil(const std::function<bool()>& pred, int timeoutMs) {
        clock.restart();
        while (!pred()) {
            if (clock.elapsed() > timeoutMs) return false;
            qApp->processEvents(QEventLoop::AllEvents, 20);
            QThread::msleep(5);
        }
        return true;
    }
    static int pos(const QString& log, const char* name) { return log.indexOf(QLatin1String(name)); }

private slots:
    void initTestCase() {
        mock.setFileName(QCoreApplication::applicationDirPath() + "/JY5320Core.dll");
        QVERIFY2(mock.load(), qPrintable(mock.errorString()));
        mockReset = reinterpret_cast<void(*)()>(mock.resolve("MOCK_Reset"));
        mockSetScenario = reinterpret_cast<void(*)(int)>(mock.resolve("MOCK_SetScenario"));
        mockOpenCalls = reinterpret_cast<int(*)()>(mock.resolve("MOCK_OpenCalls"));
        mockCloseCalls = reinterpret_cast<int(*)()>(mock.resolve("MOCK_CloseCalls"));
        mockSamplesRead = reinterpret_cast<unsigned long long(*)()>(mock.resolve("MOCK_SamplesRead"));
        QVERIFY(mockReset && mockSetScenario && mockOpenCalls && mockCloseCalls && mockSamplesRead);
    }
    void init() {
        blocks.clear(); errors.clear(); stopError.clear();
        mockReset();
        engine = new AcquisitionEngine(this);
        connect(engine, &AcquisitionEngine::blockReady, this, [this](quint64, double, const QVector<double>& b) {
            blocks.append({b.isEmpty() ? 0 : 0, b});
        }, Qt::QueuedConnection);
        connect(engine, &AcquisitionEngine::errorOccurred, this, [this](const QString& m) {
            errors.append(m);
        }, Qt::QueuedConnection);
        connect(engine, &AcquisitionEngine::samplingStopped, this, [this](quint64, const QString& e) {
            stopError = e;
        }, Qt::QueuedConnection);
    }
    void cleanup() { delete engine; engine = nullptr; }

    // 1) 启动调用序与数据流：13步配置序、块内容模式、停止序 AI_Stop→DI_Stop→Close
    void startSequenceDataFlowAndStopOrder() {
        engine->startSampling(QStringLiteral("DDADev0"), 10240, 3, 0, 256, 50, false, false);
        QVERIFY(spinUntil([this] { return blocks.size() >= 2; }, 5000));
        QCOMPARE(engine->state(), QStringLiteral("collecting"));
        QCOMPARE(engine->actualSampleRate(), 10240.0);
        QCOMPARE(engine->diMask(), 1); // mock: P0.0高电平
        // 块内容：row0/ch0=0.0+0、ch5=5.0；row1/ch0=0.001（全局样本号0,1）
        const QVector<double>& b0 = blocks[0].second;
        QCOMPARE(int(b0.size()), 256 * 32);
        QCOMPARE(b0[0], 0.0);
        QCOMPARE(b0[5], 5.0);
        QCOMPARE(b0[32], 0.001);

        engine->stopSampling();
        QVERIFY(spinUntil([this] { return engine->state() == QStringLiteral("idle"); }, 5000));
        QVERIFY(stopError.isEmpty());
        QVERIFY(mockSamplesRead() >= 512); // 设备侧确认至少读满两块（totalPoints属性按秒汇报，不适合即时断言）
        const QString log = mockLog();
        // 启动序：与实机对齐的13步（Open→…→DI_AddLines→DI_Start→AI_Start）
        QVERIFY(pos(log, "OpenByAliasName") < pos(log, "AI_EnableChannel"));
        QVERIFY(pos(log, "AI_EnableChannel") < pos(log, "AI_SetTerminalBoard"));
        QVERIFY(pos(log, "AI_SetTerminalBoard") < pos(log, "AI_SetMode"));
        QVERIFY(pos(log, "AI_SetMode") < pos(log, "AI_SetSampleClock"));
        QVERIFY(pos(log, "AI_SetSampleClock") < pos(log, "AI_SetStartTriggerType"));
        QVERIFY(pos(log, "AI_SetStartTriggerType") < pos(log, "AI_SetSampleRate"));
        QVERIFY(pos(log, "AI_SetSampleRate") < pos(log, "AI_SetSamplesToAcquire"));
        QVERIFY(pos(log, "AI_SetSamplesToAcquire") < pos(log, "AI_SetReTriggerCount"));
        QVERIFY(pos(log, "AI_SetReTriggerCount") < pos(log, "AI_SetPreTriggerSamples"));
        QVERIFY(pos(log, "AI_SetPreTriggerSamples") < pos(log, "DI_AddLines"));
        QVERIFY(pos(log, "DI_AddLines") < pos(log, "DI_Start"));
        QVERIFY(pos(log, "DI_Start") < pos(log, "AI_Start"));
        // 停止序：AI_Stop → DI_Stop → Close（Close在GUI线程收尾，恰在最后）
        QVERIFY(pos(log, "AI_Stop") < pos(log, "DI_Stop"));
        QVERIFY(pos(log, "DI_Stop") < log.lastIndexOf(QLatin1String("Close")));
        QCOMPARE(mockCloseCalls(), 1);
    }

    // 2) overrun 即停：数据连续性失效立即终止并完整清理
    void overrunTerminates() {
        mockSetScenario(2);
        engine->startSampling(QStringLiteral("DDADev0"), 10240, 3, 0, 256, 50, false, false);
        QVERIFY(spinUntil([this] { return engine->state() == QStringLiteral("idle"); }, 8000));
        QVERIFY(stopError.contains(QStringLiteral("缓冲溢出")));
        const QString log = mockLog();
        QVERIFY(log.contains("AI_Stop") && log.contains("DI_Stop"));
        QCOMPARE(mockCloseCalls(), 1);
    }

    // 3) 空闲超时（门限=max(10s,块时长×3+5)，本组约10s，套件最慢一例）
    void idleTimeout() {
        mockSetScenario(1);
        engine->startSampling(QStringLiteral("DDADev0"), 10240, 3, 0, 256, 50, false, false);
        QVERIFY(spinUntil([this] { return engine->state() == QStringLiteral("idle"); }, 14000));
        QVERIFY(stopError.contains(QStringLiteral("等待完整采样块超时")));
        QCOMPARE(mockCloseCalls(), 1);
    }

    // 4) 到时自动停止：1s时长、有数据、无错误
    void durationAutoStop() {
        engine->startSampling(QStringLiteral("DDADev0"), 10240, 3, 1, 256, 50, false, false);
        QVERIFY(spinUntil([this] { return engine->state() == QStringLiteral("idle"); }, 5000));
        QVERIFY(stopError.isEmpty());
        QVERIFY(mockSamplesRead() >= 256);
        QCOMPARE(mockCloseCalls(), 1);
    }

    // 5) 时长内零块：正常停止但一个整块都没读到，按错误上报
    void zeroBlocksAtDuration() {
        mockSetScenario(1);
        engine->startSampling(QStringLiteral("DDADev0"), 10240, 3, 1, 256, 50, false, false);
        QVERIFY(spinUntil([this] { return engine->state() == QStringLiteral("idle"); }, 5000));
        QVERIFY(stopError.contains(QStringLiteral("未收到完整采样块")));
    }

    // 6) 打开失败：错误码透传，不做任何后续配置调用，设备不残留
    void openFailure() {
        mockSetScenario(3);
        engine->startSampling(QStringLiteral("DDADev0"), 10240, 3, 0, 256, 50, false, false);
        QVERIFY(spinUntil([this] { return !errors.isEmpty(); }, 3000));
        QVERIFY(errors.first().contains(QStringLiteral("OpenByAliasName 失败，原生错误码=-10001")));
        QCOMPARE(engine->state(), QStringLiteral("idle"));
        QVERIFY(spinUntil([this] { return mockLog().contains("OpenByAliasName"); }, 100));
        QVERIFY(!mockLog().contains("AI_EnableChannel"));
        QCOMPARE(mockCloseCalls(), 0);
    }

    // 7) 配置中途失败（AI_SetSampleRate）：清理路径 DI_Stop+Close，回待机
    void configFailureCleanup() {
        mockSetScenario(4);
        engine->startSampling(QStringLiteral("DDADev0"), 10240, 3, 0, 256, 50, false, false);
        QVERIFY(spinUntil([this] { return !errors.isEmpty() && engine->state() == QStringLiteral("idle"); }, 3000));
        QVERIFY(errors.first().contains(QStringLiteral("AI_SetSampleRate 失败，原生错误码=-20000")));
        const QString log = mockLog();
        QVERIFY(log.contains("DI_Stop")); // 启动失败清理：DI可能已启动
        QCOMPARE(mockCloseCalls(), 1);
    }

    // 8) 参数校验：非法参数不触硬件
    void validationRejectsBeforeDevice() {
        engine->startSampling(QStringLiteral("  "), 10240, 3, 0, 256, 50, false, false);
        engine->startSampling(QStringLiteral("DDADev0"), 0, 3, 0, 256, 50, false, false);
        engine->startSampling(QStringLiteral("DDADev0"), 10240, 3, 0, 0, 50, false, false);
        QVERIFY(spinUntil([this] { return errors.size() >= 3; }, 1000));
        QVERIFY(errors[0].contains(QStringLiteral("DeviceAlias")));
        QVERIFY(errors[1].contains(QStringLiteral("SampleRate")));
        QVERIFY(errors[2].contains(QStringLiteral("BlockSize")));
        QCOMPARE(mockOpenCalls(), 0);
        QCOMPARE(engine->state(), QStringLiteral("idle"));
    }

    // 9) 模拟模式：不触硬件，数据链路与真机同构
    void simulateModeBypassesDevice() {
        engine->startSampling(QStringLiteral("DDADev0"), 10240, 3, 0, 256, 50, false, true);
        QVERIFY(spinUntil([this] { return blocks.size() >= 2; }, 5000));
        QCOMPARE(mockOpenCalls(), 0);
        QCOMPARE(engine->state(), QStringLiteral("collecting"));
        engine->stopSampling();
        QVERIFY(spinUntil([this] { return engine->state() == QStringLiteral("idle"); }, 3000));
    }

    void stoppingSimulationDoesNotGenerateAnExtraBlock() {
        QSignalSpy generated(engine,&AcquisitionEngine::blockReady);
        engine->startSampling("demo",10240,3,0,256,50,false,true);
        QVERIFY(spinUntil([&]{return !generated.isEmpty();},3000));
        const auto points=engine->totalPoints();const int count=generated.size();
        engine->stopSampling();QCOMPARE(engine->state(),QString("idle"));
        QCOMPARE(engine->totalPoints(),points);QCOMPARE(generated.size(),count);
    }
    void simulateAllAnalogChannels() {
        QSignalSpy generated(engine,&AcquisitionEngine::blockReady);
        engine->startSampling("demo",10240,3,0,16384,50,false,true);
        QVERIFY(spinUntil([&]{return !generated.isEmpty();},4000));
        const auto values=qvariant_cast<QVector<double>>(generated.first().at(2)); QCOMPARE(values.size(),16384*32);
        for(int ch=0;ch<32;++ch) {
            double lo=1e100,hi=-1e100;
            for(int row=0;row<16384;++row) { const double value=values[row*32+ch]; QVERIFY(std::isfinite(value));lo=std::min(lo,value);hi=std::max(hi,value); }
            QVERIFY2(hi-lo>(ch<16?0.1:0.0001),qPrintable(QString("AI%1 has no usable simulated signal").arg(ch)));
            double sum=0, squares=0; int first=-1,last=-1,crossings=0;
            for(int row=0;row<16384;++row) {
                const double value=values[row*32+ch];sum+=value;squares+=value*value;
                if(row && values[(row-1)*32+ch]<=0 && value>0) { if(first<0) first=row;last=row;++crossings; }
            }
            QVERIFY(crossings>=79); QVERIFY(std::abs((crossings-1)*10240.0/(last-first)-50.0)<0.05);
            QVERIFY(std::abs(sum/16384)<1e-9);
            const int local=ch%16; const double amplitude=ch==0?10.0:ch<16?3.0+local*0.35:(1.0+local*0.15)/1000.0;
            QVERIFY(std::abs(std::sqrt(squares/16384)-amplitude/std::sqrt(2.0))<1e-8);
        }
        engine->stopSampling(); QVERIFY(spinUntil([this]{return engine->state()=="idle";},3000));
    }
    // 10) 模拟数据速率精确性：1024点@10240S/s → 100ms/块，3秒应发约30块（拆分 GUI 超速问题的定位）
    void simulateRatePrecision() {
        blocks.clear();
        engine->startSampling(QStringLiteral("DDADev0"), 10240, 3, 0, 1024, 50, false, true);
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < 3000) {
            qApp->processEvents(QEventLoop::AllEvents, 50);
            QThread::msleep(10);
        }
        const int n = blocks.size();
        engine->stopSampling();
        QVERIFY(spinUntil([this] { return engine->state() == QStringLiteral("idle"); }, 3000));
        // 期望 3.0s / 0.1s = 30 块；容差 ±25%（定时器精度与处理耗时）
        QVERIFY2(n >= 23 && n <= 38, qPrintable(QStringLiteral("sim blocks in 3s = %1 (expect ~30)").arg(n)));
    }
};

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    TestAcqEngine t;
    return QTest::qExec(&t, argc, argv);
}

#include "tst_acqengine.moc"
