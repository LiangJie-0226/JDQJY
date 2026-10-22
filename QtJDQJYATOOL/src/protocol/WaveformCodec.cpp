/** @file WaveformCodec.cpp @brief wsrtt v3.0风格ADC波形协议帧编解码实现 */
#include "WaveformCodec.h"

namespace
{
/* 帧头固定4字节 FE FE FE 68，与BACP首字节0xBA无歧义。 */
constexpr char kSync0 = char(0xFE);
constexpr char kSync3 = char(0x68);

constexpr quint8 kCmdRealtime = 0x01;
constexpr quint8 kCmdConfig = 0x03;
constexpr quint8 kCmdStartStop = 0x08;
constexpr quint8 kCmdReply = 0x09;
constexpr quint8 kCmdStatus = 0x0A;

/* 0x01帧头长度：sync(4)+cmd(1)+ch(1)+seq(4)+len(2)。 */
constexpr int kRealtimeHeaderSize = 12;
/* 样本最大字节数防御上限（int24×240=720）。 */
constexpr int kRealtimeMaxBody = 2048;

/** 小端读u16。 */
quint16 readLe16(const char *p)
{
    return quint16(quint8(p[0]) | (quint16(quint8(p[1])) << 8));
}

/** 小端读u32。 */
quint32 readLe32(const char *p)
{
    return quint32(quint8(p[0])) | (quint32(quint8(p[1])) << 8) |
           (quint32(quint8(p[2])) << 16) | (quint32(quint8(p[3])) << 24);
}

/** 小端写u16/u32。 */
void writeLe16(char *p, quint16 value)
{
    p[0] = char(value & 0xFFU);
    p[1] = char((value >> 8) & 0xFFU);
}

void writeLe32(char *p, quint32 value)
{
    p[0] = char(value & 0xFFU);
    p[1] = char((value >> 8) & 0xFFU);
    p[2] = char((value >> 16) & 0xFFU);
    p[3] = char((value >> 24) & 0xFFU);
}

/** 3字节小端有符号数（int24）符号扩展。 */
qint32 readLe24Signed(const char *p)
{
    const quint32 raw = quint32(quint8(p[0])) | (quint32(quint8(p[1])) << 8) |
                        (quint32(quint8(p[2])) << 16);
    if ((raw & 0x800000U) != 0U) {
        return qint32(raw | 0xFF000000U);
    }
    return qint32(raw);
}
} // namespace

WaveformCodec::WaveformCodec(QObject *parent)
    : QObject(parent)
{
}

void WaveformCodec::reset()
{
    m_buffer.clear();
}

void WaveformCodec::feed(const QByteArray &data)
{
    m_buffer.append(data);
    if (m_buffer.size() > 64 * 1024) {
        /* 无帧头的大量垃圾数据防御：保留尾部少量字节继续找同步。 */
        m_buffer = m_buffer.right(8);
    }

    int pos = 0;
    const int total = m_buffer.size();
    while (pos + 4 <= total) {
        /* 帧头匹配：前3字节0xFE，第4字节0x68；失败则丢1字节继续找。 */
        if (m_buffer.at(pos) != kSync0 || m_buffer.at(pos + 1) != kSync0 ||
            m_buffer.at(pos + 2) != kSync0 || m_buffer.at(pos + 3) != kSync3) {
            pos++;
            continue;
        }

        const quint8 cmd = quint8(m_buffer.at(pos + 4));
        int frameSize = 0;
        if (cmd == kCmdRealtime) {
            if (pos + kRealtimeHeaderSize > total) {
                break; /* 头未收齐，等待更多数据。 */
            }
            frameSize = kRealtimeHeaderSize +
                        int(readLe16(m_buffer.constData() + pos + 10));
            if (frameSize > kRealtimeHeaderSize + kRealtimeMaxBody) {
                pos += 4; /* 超长视为假帧，跳过帧头重同步。 */
                continue;
            }
        } else if (cmd == kCmdReply) {
            frameSize = 7;
        } else if (cmd == kCmdStatus) {
            frameSize = 12;
        } else {
            /* 工具不接收0x04校准应答（当前版本无校准界面），按假帧重同步。 */
            pos += 4;
            continue;
        }

        if (pos + frameSize > total) {
            break; /* 整帧未收齐。 */
        }

        const char *frame = m_buffer.constData() + pos;
        if (cmd == kCmdRealtime) {
            const int channel = quint8(frame[5]);
            const quint32 sequence = readLe32(frame + 6);
            const int body = frameSize - kRealtimeHeaderSize;
            QVector<qint32> samples;
            const int width = (body % 3 == 0) ? 3 : 2;
            samples.reserve(body / width);
            if (width == 3) {
                for (int i = 0; i + 3 <= body; i += 3) {
                    samples.append(readLe24Signed(frame + kRealtimeHeaderSize + i));
                }
            } else {
                for (int i = 0; i + 2 <= body; i += 2) {
                    const quint16 raw = readLe16(frame + kRealtimeHeaderSize + i);
                    samples.append(qint16(raw));
                }
            }
            emit realtimeReceived(channel, sequence, samples);
        } else if (cmd == kCmdReply) {
            emit replyReceived(quint8(frame[5]), quint8(frame[6]));
        } else { /* kCmdStatus */
            emit statusReceived(quint8(frame[5]), readLe32(frame + 6),
                                readLe16(frame + 10));
        }
        pos += frameSize;
    }

    if (pos > 0) {
        m_buffer.remove(0, pos);
    }
}

QByteArray WaveformCodec::buildConfig(quint8 channel, SampleMode mode, quint16 rateHz)
{
    QByteArray frame(12, char(0));
    char *p = frame.data();
    p[0] = kSync0;
    p[1] = kSync0;
    p[2] = kSync0;
    p[3] = kSync3;
    p[4] = char(kCmdConfig);
    p[5] = char(channel);
    p[6] = char(0x05); /* 类型固定0x05=ADC波形通道，与固件校验一致。 */
    p[7] = char(0);    /* range保留。 */
    p[8] = char(mode);
    p[9] = char(0);    /* model保留。 */
    writeLe16(p + 10, rateHz);
    return frame;
}

QByteArray WaveformCodec::buildStartStop(quint8 channel, bool start)
{
    QByteArray frame(7, char(0));
    char *p = frame.data();
    p[0] = kSync0;
    p[1] = kSync0;
    p[2] = kSync0;
    p[3] = kSync3;
    p[4] = char(kCmdStartStop);
    p[5] = char(channel);
    p[6] = start ? char(1) : char(0);
    return frame;
}
