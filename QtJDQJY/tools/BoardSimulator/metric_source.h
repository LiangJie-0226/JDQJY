/**
 * @file metric_source.h
 * @brief 继电器指标模拟数据源：按指标位给出标称值、抖动、越限值和无效标记。
 *
 * 标称值参照仓库种子型号（Finder 55.34 / OMRON MY4N-02 DC24，24V 四组转换触点），
 * 默认全部落在种子阈值之内；把指标位加入 failBits 或 invalidBits 即可制造
 * “超限”与“无有效采样”两类异常数据。
 */
#ifndef METRIC_SOURCE_H
#define METRIC_SOURCE_H

#include "bacp_frame.h"

#include <QRandomGenerator>
#include <QSet>

namespace sim {
/** @brief 一项指标在线路上的取值特性；数值均为线路整数单位。 */
struct MetricProfile {
    int itemBit;           ///< 指标位编号0~11。
    const char *name;      ///< 日志用英文名。
    qint32 nominal;        ///< 标称值。
    qint32 jitter;         ///< 随机抖动幅度。
    qint32 outOfLimit;     ///< 越限模拟值。
    quint8 unit;           ///< 线路单位（bacp::Unit）。
};

/** @brief 一次指标取值。 */
struct MetricSample {
    qint32 value = 0;         ///< 线路整数值。
    bool valid = true;        ///< 是否有效。
    quint32 faultFlags = 0U;  ///< 无效原因位图。
    quint8 unit = 0U;         ///< 线路单位。
};

/**
 * @class MetricSource
 * @brief 为一块模拟板卡生成带抖动的指标值，并支持按指标位注入异常。
 */
class MetricSource {
public:
    /** @brief 用固定种子创建数据源，保证同一参数下数据可复现。 */
    explicit MetricSource(quint32 seed = 0U);

    /** @brief 设置超限指标位和无效指标位。 */
    void setOutcome(const QSet<int> &failBits, const QSet<int> &invalidBits);

    /**
     * @brief 取一项指标值。
     * @param itemBit 指标位编号0~11。
     * @param group 触点组下标0~3；-1表示全局单值。
     */
    MetricSample sample(int itemBit, int group = -1) const;

    /** @brief 返回指标位的取值特性；越界时返回位0的特性。 */
    static const MetricProfile &profile(int itemBit);

    const QSet<int> &failBits() const { return m_failBits; }
    const QSet<int> &invalidBits() const { return m_invalidBits; }

private:
    mutable QRandomGenerator m_random;
    QSet<int> m_failBits;
    QSet<int> m_invalidBits;
};
} // namespace sim

#endif // METRIC_SOURCE_H
