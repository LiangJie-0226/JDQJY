/** @file WaveformService.h @brief 波形数据服务：通道缓存、时间轴、命令下发与统计 */
#pragma once

#include <QObject>
#include <QVector>
#include <QPointF>
#include <QDateTime>

#include "../comm/ToolServer.h"
#include "../protocol/WaveformCodec.h"

/** 单通道统计结果（对可见窗口内样本计算）。 */
struct WaveformStats
{
    bool valid = false;      /**< 窗口内是否有样本。 */
    double minValue = 0.0;   /**< 最小值（mV或原码）。 */
    double maxValue = 0.0;   /**< 最大值。 */
    double avgValue = 0.0;   /**< 平均值。 */
};

/**
 * @class WaveformService
 * @brief 组合ToolServer与WaveformCodec，维护16通道样本环形缓存与时间轴，
 *        提供窗口取数、统计、命令下发（0x03配置/0x08启停）与CSV导出。
 *
 *        时间轴：每通道以首包到达时刻为锚点，按实际采样率推进；
 *        包顺序号跳号按整包长度推进时间轴并计入接收丢包。
 */
class WaveformService : public QObject
{
    Q_OBJECT

public:
    static constexpr int kChannelCount = 16;   /**< ADS1278固定16通道。 */
    static constexpr double kFrameRateHz = 6592.0; /**< 固件侧有效帧率基准。 */

    explicit WaveformService(QObject *parent = nullptr);

    /** @brief 绑定链路服务并建立信号通路；重复调用安全。 */
    void attachServer(ToolServer *server);

    /** @brief 设置样本模式与请求采样率并下发0x03配置帧（广播0xFF）。 */
    void applyConfig(WaveformCodec::SampleMode mode, int rateHz);

    /** @brief 设置通道上送使能并下发0x08帧；界面复选框状态由此同步。 */
    void setChannelEnabled(int channel, bool enabled);

    /** @brief 下发当前使能集合（新连接建立后自动调用）。 */
    void resendEnabledSet();

    /** @brief 清空全部通道缓存与统计（不清通道使能）。 */
    void clearBuffers();

    /**
     * @brief 取通道在窗口内的样本对（t为epoch毫秒，随QDateTimeAxis使用）。
     * @return 采样点列表，按时间升序；无数据返回空。
     */
    QVector<QPointF> windowData(int channel, double tStart, double tEnd) const;

    /** @brief 计算通道在窗口内的min/max/avg统计（t为epoch毫秒）。 */
    WaveformStats windowStats(int channel, double tStart, double tEnd) const;

    /**
     * @brief 取通道在时刻t（epoch毫秒）的最邻近样本值。
     * @param ok 置true表示通道存在可匹配样本。
     */
    double valueAt(int channel, double t, bool *ok = nullptr) const;

    /** @brief 通道缓存内最新样本时刻（epoch毫秒）；无数据返回0。 */
    double latestTime(int channel) const;

    /** @brief 通道是否有数据。 */
    bool channelHasData(int channel) const;

    /** @brief 当前生效的采样模式。 */
    WaveformCodec::SampleMode sampleMode() const { return m_mode; }

    /** @brief 请求采样率。 */
    int requestedRate() const { return m_rateHz; }

    /** @brief 实际采样率（6592/分频）。 */
    double actualRate() const;

    /** @brief 接收包计数与跳号丢包计数。 */
    quint64 rxPackets() const { return m_rxPackets; }
    quint64 rxDrops() const { return m_rxDrops; }

    /**
     * @brief 导出全部通道缓存为CSV（分通道块格式）。
     * @return true=写文件成功。
     */
    bool exportCsv(const QString &path) const;

signals:
    /** @brief 链路接入/断开。 */
    void connectionChanged(bool connected, const QString &description);

    /** @brief 0x0A状态帧：state 0空闲/1上传中/2试验忙暂停。 */
    void deviceStatusChanged(int state, quint32 revision, quint16 sendDrops);

    /** @brief 0x09返回码（error非0时同时进入事件日志）。 */
    void replySeen(quint8 command, quint8 error);

    /** @brief 事件日志（连接、命令、丢包等，供界面提示信息区显示）。 */
    void eventMessage(const QString &message);

private slots:
    void onRealtime(int channel, quint32 sequence, const QVector<qint32> &samples);
    void onStatus(quint8 state, quint32 revision, quint16 drops);
    void onReply(quint8 command, quint8 error);
    void onConnection(bool connected, const QString &description);

private:
    /** 单通道缓存与接收状态。 */
    struct ChannelData
    {
        bool wanted = false;        /* 界面请求上送的开关。 */
        bool hasSeq = false;        /* 是否已建立顺序号基准。 */
        quint32 seqExpected = 0;    /* 下一期望包顺序号。 */
        qint64 anchorMs = 0;        /* 首包锚点时刻（epoch毫秒）。 */
        quint64 totalSamples = 0;   /* 时间轴累计样本数（含跳号补偿）。 */
        QVector<double> t;          /* 样本时刻（epoch毫秒）。 */
        QVector<qint32> v;          /* 样本值（mV或原码）。 */
    };

    /** 缓存容量上限与裁剪块大小（样本数）。 */
    static constexpr int kBufferCapacity = 60000;
    static constexpr int kBufferTrimChunk = 8192;

    void appendSamples(ChannelData &data, quint32 sequence,
                       const QVector<qint32> &samples);

    ToolServer *m_server = nullptr;      /**< 链路服务（不持有）。 */
    WaveformCodec *m_codec = nullptr;    /**< 帧编解码（持有）。 */
    ChannelData m_channels[kChannelCount];

    WaveformCodec::SampleMode m_mode = WaveformCodec::ModeInt16Mv;
    int m_rateHz = 1000;                 /* 请求采样率。 */
    quint64 m_rxPackets = 0;             /* 收包计数。 */
    quint64 m_rxDrops = 0;               /* 顺序号跳号计数。 */
};
