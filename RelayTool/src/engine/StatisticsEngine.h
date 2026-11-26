#pragma once

#include <QVector>
#include <QtMath>
#include <algorithm>

/** @file engine/StatisticsEngine.h —— 固定滑动窗 O(1) 增量统计引擎（无 UI，可单测）。
 *
 * 设计：双端队列求窗内极值（单调队列）+ 累加器求各阶矩与功率项；
 * evictBefore 按时间裁掉窗前旧点（惰性：只推进 base 游标，超阈值再物理压缩）。
 * 正确性由 tst_statistics 用随机数据对全量暴力扫描逐点比对锁死。 */

struct StatsSnapshot {
    double min = 0, max = 0, mean = 0, rms = 0, vpp = 0;
    double vrms = 0, irms = 0, p = 0, s = 0, pf = 0;
    qint64 n = 0;
};

class StatisticsEngine {
public:
    /// 追加一个同步采样点：t 秒；y=主通道工程量；v/i=电压/电流基准工程量（无基准传 0）
    void push(double t, double y, double v, double i) {
        buf_.append(Pt{t, y, v, i});
        sum_ += y; sumSq_ += y * y;
        sumV_ += v; sumSqV_ += v * v;
        sumI_ += i; sumSqI_ += i * i;
        sumP_ += v * i;
        const int idx = buf_.size() - 1;
        while (!minD_.isEmpty() && buf_[minD_.last()].y >= y) minD_.removeLast();
        minD_.append(idx);
        while (!maxD_.isEmpty() && buf_[maxD_.last()].y <= y) maxD_.removeLast();
        maxD_.append(idx);
    }

    /// 裁掉 t < tCut 的旧点（调用方保证 tCut 单调不减）
    void evictBefore(double tCut) {
        while (base_ < buf_.size() && buf_[base_].t < tCut) {
            const Pt& p = buf_[base_];
            sum_ -= p.y; sumSq_ -= p.y * p.y;
            sumV_ -= p.v; sumSqV_ -= p.v * p.v;
            sumI_ -= p.i; sumSqI_ -= p.i * p.i;
            sumP_ -= p.v * p.i;
            ++base_;
        }
        while (!minD_.isEmpty() && minD_.first() < base_) minD_.removeFirst();
        while (!maxD_.isEmpty() && maxD_.first() < base_) maxD_.removeFirst();
        if (base_ > 65536) { // 物理压缩，避免游标无限增长占用内存
            const int n = buf_.size() - base_;
            std::copy(buf_.begin() + base_, buf_.end(), buf_.begin());
            buf_.resize(n);
            for (int& i : minD_) i -= base_;
            for (int& i : maxD_) i -= base_;
            base_ = 0;
        }
    }

    void reset() {
        buf_.clear(); minD_.clear(); maxD_.clear();
        base_ = 0;
        sum_ = sumSq_ = sumV_ = sumSqV_ = sumI_ = sumSqI_ = sumP_ = 0;
    }

    /// O(1) 取当前窗统计；窗空返回 false
    bool snapshot(StatsSnapshot& out) const {
        const int n = buf_.size() - base_;
        if (n <= 0) return false;
        out.min = buf_[minD_.first()].y;
        out.max = buf_[maxD_.first()].y;
        out.mean = sum_ / n;
        out.rms = std::sqrt(sumSq_ / n);
        out.vpp = out.max - out.min;
        out.vrms = std::sqrt(sumSqV_ / n);
        out.irms = std::sqrt(sumSqI_ / n);
        out.p = sumP_ / n;
        out.s = out.vrms * out.irms;
        out.pf = out.s > 1e-12 ? out.p / out.s : 0;
        out.n = n;
        return true;
    }

    int size() const { return buf_.size() - base_; }

private:
    struct Pt { double t, y, v, i; };
    QVector<Pt> buf_;
    int base_ = 0;                 ///< 已淘汰区间末尾（[base_, size) 为有效窗）
    QVector<int> minD_, maxD_;     ///< 窗内极值单调队列（存 buf_ 下标）
    double sum_ = 0, sumSq_ = 0, sumV_ = 0, sumSqV_ = 0, sumI_ = 0, sumSqI_ = 0, sumP_ = 0;
};
