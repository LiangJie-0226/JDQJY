/** @file WaveformCodec.h @brief wsrtt v3.0风格ADC波形协议帧编解码（FE FE FE 68帧系） */
#pragma once

#include <QObject>
#include <QByteArray>
#include <QVector>
#include <QtGlobal>

/**
 * @class WaveformCodec
 * @brief 解析下位机上行帧（0x01实时数据/0x09返回码/0x0A状态）并构造下行命令帧（0x03配置/0x08启停）。
 *
 *        帧格式与 EsJDQJY app_waveform.c / app_waveform_net.c 逐字节一致：
 *        - 0x01 实时数据（MCU→Tool，12B头）：FE FE FE 68 01 ch seq(u32) len(u16) samples[len]
 *        - 0x09 返回码（MCU→Tool，7B）：FE FE FE 68 09 cmd err
 *        - 0x0A 状态通知（MCU→Tool，12B）：FE FE FE 68 0A state revision(u32) drops(u16)
 *        - 0x03 配置（Tool→MCU，12B）：FE FE FE 68 03 ch type(0x05) range mode model rate(u16)
 *        - 0x08 启停（Tool→MCU，7B）：FE FE FE 68 08 ch on/off
 *
 *        本类只做字节级编解码，不持有网络连接，不依赖UI。
 */
class WaveformCodec : public QObject
{
    Q_OBJECT

public:
    /** 采样表示模式：0x03帧mode字段的bit0，决定样本宽度与单位。 */
    enum SampleMode
    {
        ModeInt16Mv = 0,   /**< 16位工程量，单位mV（固件侧校准输出/1000）。 */
        ModeInt24Raw = 1   /**< 24位原码（校准旁路或换算后的定点值）。 */
    };

    explicit WaveformCodec(QObject *parent = nullptr);

    /**
     * @brief 喂入TCP原始字节流，增量解析完整帧并通过信号抛出。
     * @param data 任长度字节块；内部维护状态机，乱首字节自动丢弃重同步。
     */
    void feed(const QByteArray &data);

    /** @brief 复位接收状态机（链路断开时调用）。 */
    void reset();

    /** @brief 构造0x03配置帧；ch=0xFF广播至全部16通道。 */
    static QByteArray buildConfig(quint8 channel, SampleMode mode, quint16 rateHz);

    /** @brief 构造0x08开始/停止帧；ch=0xFF操作全部通道。 */
    static QByteArray buildStartStop(quint8 channel, bool start);

    /** @brief 每包样本数（与固件APP_WAVEFORM_PACKET_SAMPLES一致）。 */
    static constexpr int kPacketSamples = 240;

signals:
    /**
     * @brief 收到完整0x01实时数据帧。
     * @param channel 通道号0~15。
     * @param sequence 包顺序号（跳号=丢包可检）。
     * @param samples 本包样本（已按配置宽度解出，保留原始数值单位）。
     */
    void realtimeReceived(int channel, quint32 sequence, const QVector<qint32> &samples);

    /** @brief 收到0x09返回码帧；error=0表示命令受理成功。 */
    void replyReceived(quint8 command, quint8 error);

    /** @brief 收到0x0A状态通知帧；state: 0空闲/1上传中/2试验忙暂停。 */
    void statusReceived(quint8 state, quint32 revision, quint16 drops);

private:
    QByteArray m_buffer;   /**< 未消费的接收残留。 */
};
