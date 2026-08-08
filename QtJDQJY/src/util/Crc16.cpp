#include "Crc16.h"

/**
 * @file Crc16.cpp
 * @brief CRC16 校验计算工具实现文件
 *
 * 实现逐位 CRC16 计算逻辑，使用多项式 0x1021（CRC-CCITT）。
 */

namespace Crc16 {

/**
 * @brief 逐位计算原始字节数组的 CRC16（CRC-CCITT：多项式 0x1021，初值 0xFFFF）。
 */
uint16_t calc(const uint8_t *data, int len)
{
    // 初始化 CRC 寄存器
    uint16_t crc = INIT;
    for (int i = 0; i < len; ++i) {
        // 将当前字节移入 CRC 寄存器的高 8 位
        crc ^= static_cast<uint16_t>(data[i]) << 8;
        // 逐位处理 8 个比特
        for (int j = 0; j < 8; ++j) {
            // 判断最高位是否为 1，决定是否需要异或多项式
            if (crc & 0x8000)
                crc = (crc << 1) ^ POLY;
            else
                crc <<= 1;
        }
    }
    return crc;
}

/// QByteArray 重载：转为原始字节指针后复用底层计算函数。
uint16_t calc(const QByteArray &data)
{
    // 将 QByteArray 转换为原始字节指针后复用底层计算函数
    return calc(reinterpret_cast<const uint8_t *>(data.constData()), data.size());
}

} // namespace Crc16
