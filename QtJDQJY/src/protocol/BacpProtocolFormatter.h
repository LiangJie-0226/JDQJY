/**
 * @file BacpProtocolFormatter.h
 * @brief BACP原始报文的人类可读格式化器，供通信日志和联调工具使用。
 *
 * 本类只负责解释协议字节，不负责收发数据，也不包含界面逻辑。这样可以保证
 * MainWindow等UI类只显示格式化结果，不直接依赖BACP字段偏移。
 */
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

/** @brief BACP帧中一个可展示字段的结构化解析结果。 */
struct BacpProtocolFieldInfo
{
    QString offset;      ///< 字节偏移，例如“18-21”。
    QString rawBytes;    ///< 原始十六进制字节。
    QString fieldName;   ///< 协议字段名称。
    QString parsedValue; ///< 面向用户的解析值。
};

/** @brief 一帧BACP报文的摘要、字段列表及原始字节。 */
struct BacpProtocolFrameInfo
{
    QString commandName;                  ///< 命令名称。
    QString testMode;                     ///< 测试模式；非测试帧为空。
    QString result;                       ///< 已受理、要求回复、错误等结果。
    QString crcStatus;                    ///< 正常、错误或未完成。
    QByteArray rawFrame;                  ///< 当前完整帧或未完成分片。
    QList<BacpProtocolFieldInfo> fields;  ///< 按字节顺序排列的字段。
};

/** @brief 将一个TCP字节块中的BACP帧转换为中文协议说明。 */
class BacpProtocolFormatter final
{
public:
    /**
     * @brief 解析并说明TCP字节块中的BACP帧。
     * @param data TCP本次收到或发出的原始字节。
     * @return 命令、序号、通道、参数、载荷和CRC等中文说明；数据不完整时说明缺失长度。
     */
    static QString describe(const QByteArray &data);

    /** @brief 解析TCP字节块，返回可直接绑定到表格的结构化帧信息。 */
    static QList<BacpProtocolFrameInfo> inspect(const QByteArray &data);

private:
    BacpProtocolFormatter() = delete;
};
