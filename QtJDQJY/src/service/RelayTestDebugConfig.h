/**
 * @file RelayTestDebugConfig.h
 * @brief 继电器试验联调阶段的代码级参数覆盖配置。
 *
 * 本文件只用于开发联调。正式产品应将 kStepVoltageOverrideEnabled 设为 false，
 * 使步进范围重新由测试案例 XML 的 RelayTestRule 唯一决定。
 */
#pragma once

#include <QtGlobal>

namespace RelayTestDebugConfig {

/** @brief 是否使用下方代码变量覆盖步进升压案例中的电压参数。 */
inline constexpr bool kStepVoltageOverrideEnabled = true;

/** @brief 步进升压起始电压，单位mV；例如1000表示1.000V。 */
inline constexpr qint32 kStepStartVoltageMv = 0;

/** @brief 步进升压结束电压，单位mV；例如24000表示24.000V。 */
inline constexpr qint32 kStepEndVoltageMv = 24000;

/** @brief 每次升压的电压增量，单位mV；例如100表示0.100V。 */
inline constexpr qint32 kStepIncrementVoltageMv = 100;

} // namespace RelayTestDebugConfig
