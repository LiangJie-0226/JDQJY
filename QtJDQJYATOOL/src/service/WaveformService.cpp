/** @file WaveformService.cpp @brief 波形数据服务实现 */
#include "WaveformService.h"

#include <QFile>
#include <QTextStream>

namespace
{
/** 时间轴二分查找：返回第一个 t[i] >= target 的下标（可能==size）。 */
int lowerBound(const QVector<double> &t, double target)
{
    int low = 0;
    int high = t.size();
    while (low < high) {
        const int mid = (low + high) / 2;
        if (t.at(mid) < target) {
            low = mid + 1;
        } else {
            high = mid;
        }
    }
    return low;
}
} // namespace

WaveformService::WaveformService(QObject *parent)
    : QObject(parent)
{
    m_codec = new WaveformCodec(this);
    connect(m_codec, &WaveformCodec::realtimeReceived,
            this, &WaveformService::onRealtime);
    connect(m_codec, &WaveformCodec::statusReceived,
            this, &WaveformService::onStatus);
    connect(m_codec, &WaveformCodec::replyReceived,
            this, &WaveformService::onReply);
}

void WaveformService::attachServer(ToolServer *server)
{
    if (m_server != nullptr) {
        disconnect(m_server, &ToolServer::rawDataReceived,
                   m_codec, &WaveformCodec::feed);
        disconnect(m_server, &ToolServer::clientChanged,
                   this, &WaveformService::onConnection);
    }
    m_server = server;
    if (m_server != nullptr) {
        connect(m_server, &ToolServer::rawDataReceived,
                m_codec, &WaveformCodec::feed);
        connect(m_server, &ToolServer::clientChanged,
                this, &WaveformService::onConnection);
    }
}

double WaveformService::actualRate() const
{
    const int divider = int((kFrameRateHz + m_rateHz / 2.0) / m_rateHz);
    if (divider < 1) {
        return kFrameRateHz;
    }
    return kFrameRateHz / divider;
}

void WaveformService::applyConfig(WaveformCodec::SampleMode mode, int rateHz)
{
    m_mode = mode;
    m_rateHz = rateHz;
    if ((m_server != nullptr) && m_server->hasClient()) {
        m_server->sendFrame(WaveformCodec::buildConfig(0xFF, mode,
                                                       quint16(rateHz)));
        emit eventMessage(QStringLiteral("已下发0x03配置：模式=%1 采样率=%2Hz")
                              .arg(mode == WaveformCodec::ModeInt24Raw
                                       ? QStringLiteral("int24原码")
                                       : QStringLiteral("int16(mV)"))
                              .arg(rateHz));
    }
}

void WaveformService::setChannelEnabled(int channel, bool enabled)
{
    if (channel < 0 || channel >= kChannelCount) {
        return;
    }
    m_channels[channel].wanted = enabled;
    if (enabled) {
        /* 开启前先确保配置就位（连接未建立时仅记录状态）。 */
        applyConfig(m_mode, m_rateHz);
    }
    if ((m_server != nullptr) && m_server->hasClient()) {
        m_server->sendFrame(WaveformCodec::buildStartStop(quint8(channel),
                                                          enabled));
        emit eventMessage(QStringLiteral("通道CH%1 %2")
                              .arg(channel + 1)
                              .arg(enabled ? QStringLiteral("开始上送")
                                           : QStringLiteral("停止上送")));
    }
}

void WaveformService::resendEnabledSet()
{
    if ((m_server == nullptr) || !m_server->hasClient()) {
        return;
    }
    m_server->sendFrame(WaveformCodec::buildConfig(0xFF, m_mode,
                                                   quint16(m_rateHz)));
    for (int ch = 0; ch < kChannelCount; ++ch) {
        if (m_channels[ch].wanted) {
            m_server->sendFrame(WaveformCodec::buildStartStop(quint8(ch), true));
        }
    }
    emit eventMessage(QStringLiteral("连接建立，已重发配置与使能通道"));
}

void WaveformService::clearBuffers()
{
    for (int ch = 0; ch < kChannelCount; ++ch) {
        m_channels[ch].hasSeq = false;
        m_channels[ch].totalSamples = 0;
        m_channels[ch].t.clear();
        m_channels[ch].v.clear();
    }
    m_rxPackets = 0;
    m_rxDrops = 0;
    m_codec->reset();
    emit eventMessage(QStringLiteral("已清空全部通道缓存"));
}

void WaveformService::appendSamples(ChannelData &data, quint32 sequence,
                                    const QVector<qint32> &samples)
{
    if (!data.hasSeq) {
        data.hasSeq = true;
        data.seqExpected = sequence;
        data.anchorMs = QDateTime::currentMSecsSinceEpoch();
        data.totalSamples = 0;
        data.t.clear();
        data.v.clear();
    } else if (sequence != data.seqExpected) {
        /* 跳号（或回绕）：按丢失整包推进时间轴，序号链继续衔接。 */
        quint32 gap = sequence - data.seqExpected;
        if (gap > 0x7FFFFFFFU) {
            /* u32回绕：旧包迟到按0处理。 */
            gap = 0;
        }
        data.totalSamples += quint64(gap) * quint64(WaveformCodec::kPacketSamples);
        m_rxDrops += gap;
        emit eventMessage(QStringLiteral("通道顺序号跳变，按%1包丢包补偿").arg(gap));
        data.seqExpected = sequence;
    }

    const double rate = actualRate();
    const int count = samples.size();
    data.t.reserve(data.t.size() + count);
    data.v.reserve(data.v.size() + count);
    for (int i = 0; i < count; ++i) {
        /* epoch毫秒时间戳，直接作为QDateTimeAxis与序列x值。 */
        data.t.append(double(data.anchorMs) +
                      (double(qint64(data.totalSamples) + i) / rate) * 1000.0);
        data.v.append(samples.at(i));
    }
    data.totalSamples += quint64(count);
    data.seqExpected = sequence + 1U;
    m_rxPackets++;

    if (data.t.size() > kBufferCapacity) {
        /* 超容量按块裁剪旧样本，避免逐个removeFirst的性能毛刺。 */
        const int removeCount =
            ((data.t.size() - kBufferCapacity) / kBufferTrimChunk + 1) *
            kBufferTrimChunk;
        data.t.remove(0, removeCount);
        data.v.remove(0, removeCount);
    }
}

void WaveformService::onRealtime(int channel, quint32 sequence,
                                 const QVector<qint32> &samples)
{
    if (channel < 0 || channel >= kChannelCount || samples.isEmpty()) {
        return;
    }
    appendSamples(m_channels[channel], sequence, samples);
}

void WaveformService::onStatus(quint8 state, quint32 revision, quint16 drops)
{
    emit deviceStatusChanged(int(state), revision, drops);
}

void WaveformService::onReply(quint8 command, quint8 error)
{
    emit replySeen(command, error);
    if (error != 0U) {
        emit eventMessage(QStringLiteral("命令0x%1被拒：错误码0x%2")
                              .arg(command, 2, 16, QChar('0'))
                              .arg(error, 2, 16, QChar('0')));
    }
}

void WaveformService::onConnection(bool connected, const QString &description)
{
    if (!connected) {
        m_codec->reset();
        emit eventMessage(QStringLiteral("客户端 %1 断开").arg(description));
    }
    if (connected) {
        resendEnabledSet();
        emit eventMessage(QStringLiteral("客户端 %1 接入").arg(description));
    }
    emit connectionChanged(connected, description);
}

QVector<QPointF> WaveformService::windowData(int channel, double tStart,
                                             double tEnd) const
{
    QVector<QPointF> points;
    if (channel < 0 || channel >= kChannelCount) {
        return points;
    }
    const ChannelData &data = m_channels[channel];
    if (data.t.isEmpty()) {
        return points;
    }
    const int first = lowerBound(data.t, tStart);
    for (int i = first; i < data.t.size(); ++i) {
        if (data.t.at(i) > tEnd) {
            break;
        }
        points.append(QPointF(data.t.at(i), double(data.v.at(i))));
    }
    return points;
}

WaveformStats WaveformService::windowStats(int channel, double tStart,
                                           double tEnd) const
{
    WaveformStats stats;
    if (channel < 0 || channel >= kChannelCount) {
        return stats;
    }
    const ChannelData &data = m_channels[channel];
    if (data.t.isEmpty()) {
        return stats;
    }
    const int first = lowerBound(data.t, tStart);
    double sum = 0.0;
    int count = 0;
    for (int i = first; i < data.t.size(); ++i) {
        if (data.t.at(i) > tEnd) {
            break;
        }
        const double value = double(data.v.at(i));
        if (count == 0) {
            stats.minValue = value;
            stats.maxValue = value;
        } else {
            if (value < stats.minValue) {
                stats.minValue = value;
            }
            if (value > stats.maxValue) {
                stats.maxValue = value;
            }
        }
        sum += value;
        count++;
    }
    if (count > 0) {
        stats.valid = true;
        stats.avgValue = sum / count;
    }
    return stats;
}

double WaveformService::valueAt(int channel, double t, bool *ok) const
{
    if (ok != nullptr) {
        *ok = false;
    }
    if (channel < 0 || channel >= kChannelCount) {
        return 0.0;
    }
    const ChannelData &data = m_channels[channel];
    if (data.t.isEmpty()) {
        return 0.0;
    }
    if (t <= data.t.first()) {
        if (ok != nullptr) {
            *ok = true;
        }
        return double(data.v.first());
    }
    if (t >= data.t.last()) {
        if (ok != nullptr) {
            *ok = true;
        }
        return double(data.v.last());
    }
    const int index = lowerBound(data.t, t);
    /* index-1与index夹取，取更近者。 */
    const double before = data.t.at(index - 1);
    const double after = data.t.at(index);
    const int chosen = (t - before) <= (after - t) ? index - 1 : index;
    if (ok != nullptr) {
        *ok = true;
    }
    return double(data.v.at(chosen));
}

double WaveformService::latestTime(int channel) const
{
    if (channel < 0 || channel >= kChannelCount) {
        return 0.0;
    }
    const ChannelData &data = m_channels[channel];
    return data.t.isEmpty() ? 0.0 : data.t.last();
}

bool WaveformService::channelHasData(int channel) const
{
    if (channel < 0 || channel >= kChannelCount) {
        return false;
    }
    return !m_channels[channel].t.isEmpty();
}

bool WaveformService::exportCsv(const QString &path) const
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return false;
    }
    QTextStream stream(&file);
    stream.setEncoding(QStringConverter::Utf8);
    stream << "# QtJDQJYATOOL waveform export "
           << QDateTime::currentDateTime().toString(QStringLiteral(
                                                  "yyyy-MM-dd hh:mm:ss"))
           << "\n";
    stream << "# mode="
           << (m_mode == WaveformCodec::ModeInt24Raw
                   ? QStringLiteral("int24_raw")
                   : QStringLiteral("int16_mv"))
           << " rate_requested=" << m_rateHz
           << " rate_actual=" << QString::number(actualRate(), 'f', 2) << "\n";
    for (int ch = 0; ch < kChannelCount; ++ch) {
        const ChannelData &data = m_channels[ch];
        if (data.t.isEmpty()) {
            continue;
        }
        stream << "CH" << (ch + 1) << "\n";
        stream << "t_ms,value\n";
        for (int i = 0; i < data.t.size(); ++i) {
            stream << QString::number(data.t.at(i), 'f', 4) << ','
                   << data.v.at(i) << '\n';
        }
    }
    return true;
}
