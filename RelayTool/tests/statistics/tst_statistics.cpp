#include <QtTest>
#include "engine/StatisticsEngine.h"
#include "engine/TrendStore.h"
#include "engine/RingBuffer.h"

#include <algorithm>
#include <deque>
#include <tuple>

/** 统计/趋势/滚动缓冲单元测试。
 *  核心：增量滑窗统计 vs 全量暴力扫描，随机数据逐点比对（锁死 O(1) 算法正确性）。 */
class TestStatistics : public QObject {
    Q_OBJECT
private slots:

    void engineVsBruteForce() {
        StatisticsEngine eng;
        std::deque<std::tuple<double, double, double, double>> win; // (t,y,v,i) 全量窗口
        QRandomGenerator rng(42);
        const double rate = 1000.0, window = 1.5;
        for (int n = 0; n < 20000; ++n) {
            const double t = n / rate;
            const double y = rng.bounded(2000) / 100.0 - 10.0;
            const double v = rng.bounded(2000) / 100.0 - 10.0;
            const double i = rng.bounded(2000) / 100.0 - 10.0;
            eng.push(t, y, v, i);
            win.emplace_back(t, y, v, i);
            const double tCut = t - window;
            eng.evictBefore(tCut);
            while (std::get<0>(win.front()) < tCut) win.pop_front();
            if (n % 97) continue; // 抽查
            double mn = 1e300, mx = -1e300, s = 0, ss = 0, sv = 0, ssv = 0, si = 0, ssi = 0, sp = 0;
            for (const auto& p : win) {
                const double py = std::get<1>(p), pv = std::get<2>(p), pi = std::get<3>(p);
                mn = std::min(mn, py);
                mx = std::max(mx, py);
                s += py; ss += py * py;
                sv += pv; ssv += pv * pv;
                si += pi; ssi += pi * pi;
                sp += pv * pi;
            }
            const qint64 m = qint64(win.size());
            StatsSnapshot sn;
            QVERIFY(eng.snapshot(sn));
            QCOMPARE(sn.n, m);
            QCOMPARE(sn.min, mn);
            QCOMPARE(sn.max, mx);
            QVERIFY(std::abs(sn.mean - s / m) < 1e-9);
            QVERIFY(std::abs(sn.rms - std::sqrt(ss / m)) < 1e-9);
            QVERIFY(std::abs(sn.vpp - (mx - mn)) < 1e-12);
            QVERIFY(std::abs(sn.vrms - std::sqrt(ssv / m)) < 1e-9);
            QVERIFY(std::abs(sn.irms - std::sqrt(ssi / m)) < 1e-9);
            QVERIFY(std::abs(sn.p - sp / m) < 1e-9);
            const double bruteS = std::sqrt(ssv / m) * std::sqrt(ssi / m);
            QVERIFY(std::abs(sn.s - bruteS) < 1e-9);
            QVERIFY(std::abs(sn.pf - (bruteS > 1e-12 ? (sp / m) / bruteS : 0)) < 1e-9);
        }
        eng.reset();
        StatsSnapshot sn;
        QVERIFY(!eng.snapshot(sn)); // 窗空返回 false
    }

    void trendBeat() {
        TrendStore t;
        t.onSample(0.0, 1.0, 1, 2, 3); // 首点定基准时刻，窗满才记第一拍
        t.onSample(0.6, 1.0, 1, 2, 3); // 未满一窗：不记录
        QCOMPARE(t.series(0).size(), 0);
        t.onSample(1.05, 1.0, 4, 5, 6); // 满 1.0s：记录节拍点（取当时统计量）
        QCOMPARE(t.series(0).size(), 1);
        QCOMPARE(t.last(0), 4.0);
        QCOMPARE(t.last(1), 5.0);
        QCOMPARE(t.last(2), 6.0);
        QCOMPARE(t.series(0).last().x(), 1.0);
        t.onSample(2.4, 1.0, 7, 8, 9);  // 连续两拍（2.0 与溢出的下一拍不越界）
        QVERIFY(t.series(0).size() >= 2);
        QCOMPARE(t.last(0), 7.0);
        t.reset();
        QVERIFY(t.series(0).isEmpty());
        QCOMPARE(t.last(0), 0.0);
    }

    void ringBufferSemantics() {
        RingBuffer<int> r;
        QVERIFY(r.isEmpty());
        for (int i = 0; i < 10; ++i) r.append(i);
        QCOMPARE(r.size(), 10);
        QCOMPARE(r.first(), 0);
        QCOMPARE(r.last(), 9);
        QCOMPARE(r.at(3), 3);
        r.dropFront(4);
        QCOMPARE(r.size(), 6);
        QCOMPARE(r.first(), 4);
        QCOMPARE(r[2], 6);
        long long sum = 0; // range-for 按逻辑序
        for (int v : r) sum += v;
        QCOMPARE(sum, 4 + 5 + 6 + 7 + 8 + 9);
        QCOMPARE(r.toVector(), QVector<int>({4, 5, 6, 7, 8, 9}));
        r.dropFront(100); // 超量丢弃=清空
        QVERIFY(r.isEmpty());
        r.append(7);
        QCOMPARE(r.first(), 7); // 清空后可复用
        for (int i = 0; i < 100000; ++i) { // 高频滚动（触发物理压缩路径）
            r.append(i);
            r.dropFront(1);
        }
        QCOMPARE(r.size(), 1);
        QCOMPARE(r.last(), 99999);
    }
};

QTEST_MAIN(TestStatistics)
#include "tst_statistics.moc"
