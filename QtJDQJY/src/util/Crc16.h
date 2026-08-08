#ifndef CRC16_H
#define CRC16_H

/**
 * @file Crc16.h
 * @brief CRC16 校验计算工具头文件
 *
 * 提供基于 CCITT 标准的多项式 0x1021 的 CRC16 校验算法接口，
 * 支持原始字节数组和 QByteArray 两种数据输入。
 */

#include <QtGlobal>
#include <QByteArray>

namespace Crc16 {

constexpr uint16_t POLY = 0x1021; ///< CRC-CCITT 多项式
constexpr uint16_t INIT = 0xFFFF; ///< CRC 初始值

/**
 * @brief 计算字节数组的 CRC16 校验值
 * @param data 指向原始字节数据的指针
 * @param len  数据长度（字节数）
 * @return uint16_t CRC16 校验结果
 */
uint16_t calc(const uint8_t *data, int len);

/**
 * @brief 计算 QByteArray 的 CRC16 校验值
 * @param data Qt 字节数组
 * @return uint16_t CRC16 校验结果
 */
uint16_t calc(const QByteArray &data);

} // namespace Crc16

#endif // CRC16_H
