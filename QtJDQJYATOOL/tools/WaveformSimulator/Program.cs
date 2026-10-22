// 文件名称：Program.cs
// 模块名称：ADC波形上送模拟器
// 版    本：1.0
// 说    明：模拟 EsJDQJY 固件 app_waveform.c/app_waveform_net.c 行为：
//           作为TCP客户端连接上位机工具(6000端口)，解析0x03配置/0x08启停命令，
//           回复0x09返回码与0x0A状态，并按240样本/包节奏上送0x01实时帧。
//           帧格式、字段偏移、分频公式与固件逐字节一致；int16模式样本单位mV。
//           信号模型：5V(5000mV)基准电压源，偏移按50ms步进随机游走
//           (每步±8mV、累计钳位±30mV，变动发生在小数点后两位)，
//           叠加±2mV细噪声；int24模式按恒等校准换算为mV×1000原码。
// 用法：dotnet run -- [--host 127.0.0.1] [--port 6000] [--drop-every 0]

using System.Diagnostics;
using System.Net.Sockets;
using System.Text;

namespace WaveformSimulator;

/// <summary>单通道会话状态（对应固件app_waveform_channel_state_t）。/summary>
internal sealed class Channel
{
    public int Index;           // 通道号0~15（缓存编号，组帧时直接使用）
    public bool Enabled;        // 0x08控制的上送开关
    public int Width = 2;       // 样本宽度：2=int16(mV)，3=int24原码
    public int Divider = 6;     // 分频，1=全速(6592Hz帧率基准)
    public uint Sequence;       // 0x01包顺序号
    public double SampleCursor; // 已上送样本数（按时间推进）
    public long SentPackets;
    public DateTime Anchor;     // 使能时刻，时间轴锚点
    public bool AnchorSet;
    public double WalkMv;       // 5V基准上的随机游走偏移（mV，±30钳位）
    public double WalkBoundaryMs; // 下次游走更新的时间边界（锚点相对ms）

    public double ActualRate => 6592.0 / Math.Max(1, Divider);
}

internal static class Program
{
    private const int PacketSamples = 240; // 每包样本数，与固件一致
    private static readonly Random Noise = new(12345);

    private static int Main(string[] args)
    {
        /* 单实例互斥：工具为单客户端，多实例会互相顶替造成数据断流。 */
        using var singleton = new Mutex(true, @"Global\WaveformSimulator",
                                        out bool firstInstance);
        if (!firstInstance)
        {
            Console.OutputEncoding = Encoding.UTF8;
            Console.WriteLine("[sim] 已有模拟器实例在运行，本实例退出（工具为单客户端）");
            return 0;
        }

        string host = "127.0.0.1";
        int port = 6000;
        int dropEvery = 0; // 每 N 包跳一个顺序号模拟丢包；0=不模拟
        for (int i = 0; i + 1 < args.Length; i++)
        {
            switch (args[i])
            {
                case "--host": host = args[i + 1]; break;
                case "--port": int.TryParse(args[i + 1], out port); break;
                case "--drop-every": int.TryParse(args[i + 1], out dropEvery); break;
            }
        }

        Console.OutputEncoding = Encoding.UTF8;
        Console.WriteLine($"[sim] ADC波形上送模拟器启动（5V基准源模型），目标 {host}:{port}" +
                          (dropEvery > 0 ? $"，每{dropEvery}包模拟一次丢包" : ""));

        while (true)
        {
            try
            {
                using var client = new TcpClient();
                client.Connect(host, port);
                Console.WriteLine($"[sim] 已连接 {host}:{port}");
                using var stream = client.GetStream();

                var channels = NewChannels();
                var rxThread = new Thread(() => RxLoop(stream, channels))
                {
                    IsBackground = true
                };
                rxThread.Start();

                var sw = Stopwatch.StartNew();
                var lastReport = 0L;
                while (client.Connected)
                {
                    Thread.Sleep(20); // 对应固件APP_WAVEFORM_TASK_PERIOD_MS
                    Tick(stream, channels, dropEvery);
                    if (sw.ElapsedMilliseconds - lastReport >= 5000)
                    {
                        lastReport = sw.ElapsedMilliseconds;
                        Report(channels);
                    }
                }
                Console.WriteLine("[sim] 连接已断开，3秒后重连");
            }
            catch (Exception ex)
            {
                Console.WriteLine($"[sim] 异常：{ex.Message}，3秒后重连");
            }
            Thread.Sleep(3000);
        }
    }

    /// <summary>创建16通道（统一5V基准电压源模型，游走状态独立）。/summary>
    private static Channel[] NewChannels()
    {
        var channels = new Channel[16];
        for (int i = 0; i < 16; i++)
        {
            channels[i] = new Channel { Index = i };
        }
        return channels;
    }

    /// <summary>接收线程：帧头匹配FE FE FE 68后按命令字收齐整帧并处理。/summary>
    private static void RxLoop(NetworkStream stream, Channel[] channels)
    {
        var buffer = new byte[4096];
        var pending = new List<byte>(64);
        try
        {
            while (true)
            {
                int read = stream.Read(buffer, 0, buffer.Length);
                if (read <= 0)
                {
                    return;
                }
                for (int i = 0; i < read; i++)
                {
                    pending.Add(buffer[i]);
                }
                while (TryTakeFrame(pending, out byte[] frame))
                {
                    HandleFrame(stream, channels, frame);
                }
            }
        }
        catch
        {
            /* 连接断开由主循环感知。 */
        }
    }

    /// <summary>从残留字节中取出一帧（12B配置/7B启停）；取不到返回false。/summary>
    private static bool TryTakeFrame(List<byte> pending, out byte[] frame)
    {
        frame = null;
        while (pending.Count >= 5)
        {
            if (pending[0] != 0xFE || pending[1] != 0xFE || pending[2] != 0xFE ||
                pending[3] != 0x68)
            {
                pending.RemoveAt(0);
                continue;
            }
            int expected = pending[4] switch
            {
                0x03 => 12,
                0x08 => 7,
                _ => -1
            };
            if (expected < 0)
            {
                pending.RemoveRange(0, 4); // 未知命令按假帧跳过
                continue;
            }
            if (pending.Count < expected)
            {
                return false;
            }
            frame = new byte[expected];
            pending.CopyTo(0, frame, 0, expected);
            pending.RemoveRange(0, expected);
            return true;
        }
        return false;
    }

    /// <summary>处理0x03配置与0x08启停命令，行为对齐app_waveform.c。/summary>
    private static void HandleFrame(NetworkStream stream, Channel[] channels, byte[] f)
    {
        if (f[4] == 0x03)
        {
            byte ch = f[5];
            byte type = f[6];
            byte mode = f[8];
            int rate = f[10] | (f[11] << 8);
            if (type != 0x05 || rate < 1 || rate > 10000 ||
                (ch != 0xFF && ch > 15))
            {
                SendReply(stream, 0x03, 0x05);
                return;
            }
            int divider = (6592 + rate / 2) / rate;
            if (divider < 1)
            {
                divider = 1;
            }
            int first = (ch == 0xFF) ? 0 : ch;
            int last = (ch == 0xFF) ? 15 : ch;
            for (int i = first; i <= last; i++)
            {
                channels[i].Width = ((mode & 0x01) != 0) ? 3 : 2;
                channels[i].Divider = divider;
            }
            Console.WriteLine($"[sim] 0x03配置 ch={ch:X2} mode={mode} " +
                              $"rate={rate}Hz divider={divider} " +
                              $"actual={6592.0 / divider:F1}Hz width={(mode & 1) + 2}B");
            SendReply(stream, 0x03, 0x00);
            SendStatus(stream, channels);
        }
        else if (f[4] == 0x08)
        {
            byte ch = f[5];
            byte enable = f[6];
            if (enable > 1 || (ch != 0xFF && ch > 15))
            {
                SendReply(stream, 0x08, 0x05);
                return;
            }
            int first = (ch == 0xFF) ? 0 : ch;
            int last = (ch == 0xFF) ? 15 : ch;
            for (int i = first; i <= last; i++)
            {
                channels[i].Enabled = enable != 0;
                channels[i].AnchorSet = false; // 固件0x08处理同样复位环形缓冲
                channels[i].SampleCursor = 0;
                channels[i].WalkMv = 0;        // 游走状态随会话复位
                channels[i].WalkBoundaryMs = 50.0;
            }
            Console.WriteLine($"[sim] 0x08启停 ch={ch:X2} enable={enable}");
            SendReply(stream, 0x08, 0x00);
            SendStatus(stream, channels);
        }
    }

    /// <summary>发送周期：把每通道按实际速率推进整包（240样本）。/summary>
    private static void Tick(NetworkStream stream, Channel[] channels, int dropEvery)
    {
        var now = DateTime.UtcNow;
        foreach (var channel in channels)
        {
            if (!channel.Enabled)
            {
                continue;
            }
            if (!channel.AnchorSet)
            {
                channel.Anchor = now;
                channel.AnchorSet = true;
                channel.SampleCursor = 0;
            }
            double target = (now - channel.Anchor).TotalSeconds * channel.ActualRate;
            while (channel.SampleCursor + PacketSamples <= target)
            {
                SendRealtimePacket(stream, channel, dropEvery);
                channel.SampleCursor += PacketSamples;
            }
        }
    }

    /// <summary>生成并上送单通道240样本的0x01帧；序号无论成败都递增（跳号可检）。/summary>
    private static void SendRealtimePacket(NetworkStream stream, Channel channel,
                                           int dropEvery)
    {
        int width = channel.Width;
        var packet = new byte[12 + PacketSamples * width];
        packet[0] = 0xFE;
        packet[1] = 0xFE;
        packet[2] = 0xFE;
        packet[3] = 0x68;
        packet[4] = 0x01;
        packet[5] = (byte)channel.Index;
        WriteLe32(packet, 6, channel.Sequence);
        packet[10] = (byte)(PacketSamples * width & 0xFF);
        packet[11] = (byte)((PacketSamples * width >> 8) & 0xFF);

        int offset = 12;
        double rate = channel.ActualRate;
        for (int i = 0; i < PacketSamples; i++)
        {
            double tMs = (channel.SampleCursor + i) / rate * 1000.0;
            /* 5V基准偏移：每50ms随机游走一步（±8mV，累计±30mV钳位），
             * 变动集中在小数点后两位；再叠加±2mV细噪声。 */
            while (tMs >= channel.WalkBoundaryMs)
            {
                channel.WalkMv += (Noise.NextDouble() - 0.5) * 16.0;
                if (channel.WalkMv > 30.0) channel.WalkMv = 30.0;
                if (channel.WalkMv < -30.0) channel.WalkMv = -30.0;
                channel.WalkBoundaryMs += 50.0;
            }
            double mv = 5000.0 + channel.WalkMv +
                        (Noise.NextDouble() - 0.5) * 4.0;
            if (width == 3)
            {
                // int24原码模式：恒等校准下原码=工程量mV×1000。
                int value = (int)Math.Clamp(Math.Round(mv * 1000.0),
                                             -8388608.0, 8388607.0);
                packet[offset++] = (byte)(value & 0xFF);
                packet[offset++] = (byte)((value >> 8) & 0xFF);
                packet[offset++] = (byte)((value >> 16) & 0xFF);
            }
            else
            {
                // int16工程量模式：单位mV。
                short value = (short)Math.Round(mv);
                packet[offset++] = (byte)(value & 0xFF);
                packet[offset++] = (byte)((value >> 8) & 0xFF);
            }
        }

        channel.Sequence++;
        channel.SentPackets++;
        if (dropEvery > 0 && channel.SentPackets % dropEvery == 0)
        {
            // 模拟BACP队列满丢包：多跳一个顺序号，上位机按跳号补偿时间轴。
            channel.Sequence++;
            Console.WriteLine($"[sim] CH{channel.Index + 1} 模拟丢包1包");
        }
        stream.Write(packet, 0, packet.Length);
    }

    private static void WriteLe32(byte[] buffer, int offset, uint value)
    {
        buffer[offset] = (byte)(value & 0xFF);
        buffer[offset + 1] = (byte)((value >> 8) & 0xFF);
        buffer[offset + 2] = (byte)((value >> 16) & 0xFF);
        buffer[offset + 3] = (byte)((value >> 24) & 0xFF);
    }

    /// <summary>发送0x09返回码帧（7B）。/summary>
    private static void SendReply(NetworkStream stream, byte command, byte error)
    {
        var frame = new byte[] { 0xFE, 0xFE, 0xFE, 0x68, 0x09, command, error };
        stream.Write(frame, 0, frame.Length);
    }

    /// <summary>发送0x0A状态帧（12B）：state/revision/drops。/summary>
    private static void SendStatus(NetworkStream stream, Channel[] channels)
    {
        byte state = (byte)(channels.Any(c => c.Enabled) ? 1 : 0);
        var frame = new byte[]
        {
            0xFE, 0xFE, 0xFE, 0x68, 0x0A, state,
            0x00, 0x00, 0x00, 0x00, // revision=0
            0x00, 0x00              // drops=0
        };
        stream.Write(frame, 0, frame.Length);
    }

    /// <summary>每5秒汇总一次各通道上送包数。/summary>
    private static void Report(Channel[] channels)
    {
        var parts = channels
            .Select((c, i) => c.Enabled ? $"CH{i + 1}:{c.SentPackets}" : null)
            .Where(s => s != null);
        var summary = string.Join("  ", parts);
        if (summary.Length > 0)
        {
            Console.WriteLine($"[sim] 包计数 {summary}");
        }
    }
}
