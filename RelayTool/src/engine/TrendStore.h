#pragma once

#include <QPointF>
#include <QVector>

/** @file engine/TrendStore.h —— 趋势采样存储（无 UI，可单测）。
 *
 * 按统计窗节拍（windowSecs）把当前统计量落为趋势点；容量封顶后丢最旧
 * （与显示窗口滚动口径一致）。三条序列：已设双基准=Vrms/Irms/P，否则 Mean/RMS/Vpp。 */

class TrendStore {
public:
    /// 每块数据到达后调用：lastT=本块末时刻；v1/v2/v3=当前统计量（口径由调用方决定）
    void onSample(double lastT, double windowSecs, double v1, double v2, double v3) {
        if (lastT_ < 0) lastT_ = lastT;
        while (lastT - lastT_ >= windowSecs) {
            lastT_ += windowSecs;
            s_[0].append(QPointF(lastT_, v1));
            s_[1].append(QPointF(lastT_, v2));
            s_[2].append(QPointF(lastT_, v3));
            if (s_[0].size() > kMaxPoints) {
                s_[0].removeFirst();
                s_[1].removeFirst();
                s_[2].removeFirst();
            }
        }
    }

    void reset() { for (auto& s : s_) s.clear(); lastT_ = -1; }

    const QVector<QPointF>& series(int idx) const { return s_[idx]; }  ///< idx 0..2
    double last(int idx) const { return s_[idx].isEmpty() ? 0.0 : s_[idx].constLast().y(); }

private:
    static constexpr int kMaxPoints = 7200; ///< 趋势容量（30s 窗×…按需可扩展）
    QVector<QPointF> s_[3];
    double lastT_ = -1;
};
