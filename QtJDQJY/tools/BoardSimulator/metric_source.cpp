/**
 * @file metric_source.cpp
 * @brief 继电器指标模拟数据源实现。
 */
#include "metric_source.h"

namespace sim {
namespace {
/* 指标位3（保持电压）由吸合/释放电压直接取区间，不单独取标称值。 */
const MetricProfile kProfiles[] = {
    {0, "coil power", 850, 25, 1500, bacp::UnitMilliwatt},
    {1, "coil resistance", 636000, 8000, 850000, bacp::UnitMilliohm},
    {2, "pickup voltage", 16500000, 200000, 21500000, bacp::UnitMicrovolt},
    {3, "hold voltage", 0, 0, 300000, bacp::UnitMicrovolt},
    {4, "release voltage", 5500000, 200000, 1500000, bacp::UnitMicrovolt},
    {5, "contact resistance", 35, 12, 160, bacp::UnitMilliohm},
    {6, "pickup time", 9000, 1500, 26000, bacp::UnitMicrosecond},
    {7, "release time", 6000, 1200, 26000, bacp::UnitMicrosecond},
    {8, "pickup bounce", 900, 300, 3200, bacp::UnitMicrosecond},
    {9, "pickup break", 3500, 800, 20000, bacp::UnitMicrosecond},
    {10, "release break", 2500, 600, 20000, bacp::UnitMicrosecond},
    {11, "release bounce", 1600, 500, 6500, bacp::UnitMicrosecond}
};
constexpr int kProfileCount = int(sizeof(kProfiles) / sizeof(kProfiles[0]));

/** @brief 按指标类别给出“无有效采样”的故障位，取值沿用上位机 decodeFaultFlags 的位语义。 */
quint32 invalidFlag(int itemBit)
{
    if (itemBit <= 1)
        return 0x00000100U; /* 本轮无线圈有效样本 */
    if (itemBit == 5)
        return 0x00000001U; /* ADS1278无有效帧 */
    if (itemBit >= 6)
        return 0x00000080U; /* 比较器捕获模块不可用 */
    return 0x00000001U;
}
} // namespace

MetricSource::MetricSource(quint32 seed)
    : m_random(seed)
{
}

void MetricSource::setOutcome(const QSet<int> &failBits, const QSet<int> &invalidBits)
{
    m_failBits = failBits;
    m_invalidBits = invalidBits;
}

const MetricProfile &MetricSource::profile(int itemBit)
{
    const int index = itemBit >= 0 && itemBit < kProfileCount ? itemBit : 0;
    return kProfiles[index];
}

MetricSample MetricSource::sample(int itemBit, int group) const
{
    const MetricProfile &spec = profile(itemBit);
    MetricSample result;
    result.unit = spec.unit;

    if (m_invalidBits.contains(itemBit)) {
        result.valid = false;
        result.value = 0;
        result.faultFlags = invalidFlag(itemBit);
        return result;
    }
    if (m_failBits.contains(itemBit)) {
        result.value = spec.outOfLimit;
        return result;
    }

    qint32 value = spec.nominal - spec.jitter
                   + qint32(m_random.bounded(double(spec.jitter) * 2.0));
    /* 各触点组保持固定差异，便于在逐组明细里区分通道。 */
    if (group >= 0)
        value += qint32((double(group) - 1.5) * double(spec.jitter) * 0.4);
    result.value = value;
    return result;
}
} // namespace sim
