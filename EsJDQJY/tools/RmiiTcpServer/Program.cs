using System.Net;
using System.Net.Sockets;

const int listenPort = 6000;
var server = new RmiiTcpServer(listenPort);
await server.RunAsync();

internal sealed class RmiiTcpServer
{
    private readonly TcpListener _listener;
    private readonly object _responseLock = new();
    private TaskCompletionSource<ProtocolFrame>? _pendingResponse;
    private ExpectedResponse? _expected;
    private readonly List<byte> _rxBuffer = [];

    public RmiiTcpServer(int listenPort)
    {
        _listener = new TcpListener(IPAddress.Any, listenPort);
    }

    public async Task RunAsync()
    {
        PrintColor("==============================================", ConsoleColor.Magenta);
        PrintColor("RMII 上位机控制台服务端", ConsoleColor.Magenta);
        PrintColor("流程: 选协议 -> 选模式 -> 固定模板下发 -> 等待回复", ConsoleColor.Magenta);
        PrintColor("请求包=青色  回复包=绿色  错误=红色", ConsoleColor.Magenta);
        PrintColor("==============================================", ConsoleColor.Magenta);

        _listener.Start();

        while (true)
        {
            Console.WriteLine();
            Console.WriteLine("等待 RMII 设备连接...");
            using var client = await _listener.AcceptTcpClientAsync();
            client.NoDelay = true;
            Console.WriteLine($"设备已连接: {client.Client.RemoteEndPoint}");

            using var cts = new CancellationTokenSource();
            var rxTask = ReceiveLoopAsync(client, cts.Token);

            try
            {
                await WorkflowLoopAsync(client, cts.Token);
            }
            finally
            {
                cts.Cancel();
                client.Close();
                await rxTask;
            }
        }
    }

    private async Task WorkflowLoopAsync(TcpClient client, CancellationToken token)
    {
        while (!token.IsCancellationRequested && client.Connected)
        {
            var protocol = PromptProtocol();
            if (protocol < 0)
            {
                return;
            }

            var mode = PromptMode((byte)protocol);
            if (mode < 0)
            {
                return;
            }

            var template = BuildTemplate((byte)protocol, (byte)mode);
            await SendAndWaitAsync(client, template, token);
        }
    }

    private static int PromptProtocol()
    {
        while (true)
        {
            Console.WriteLine();
            Console.WriteLine("请选择协议:");
            Console.WriteLine("  01 = RTU");
            Console.WriteLine("  02 = TCP");
            Console.WriteLine("  03 = CANOPEN");
            Console.WriteLine("  04 = PROFIBUS_DP");
            Console.WriteLine("  05 = MB+");
            Console.WriteLine("  06 = SDI-12");
            Console.Write("请输入协议(HEX/Q): ");
            var input = (Console.ReadLine() ?? string.Empty).Trim();

            if (input.Equals("Q", StringComparison.OrdinalIgnoreCase))
            {
                return -1;
            }

            if (TryReadHexByte(input, out var value) && value is >= 0x01 and <= 0x06)
            {
                Console.WriteLine($"已选择协议: 0x{value:X2} ({ProtocolName(value)})");
                return value;
            }
        }
    }

    private static int PromptMode(byte protocol)
    {
        while (true)
        {
            Console.WriteLine();
            Console.WriteLine($"当前协议: 0x{protocol:X2} ({ProtocolName(protocol)})");
            Console.WriteLine("请选择模式:");
            Console.WriteLine("  01 = MASTER(主站)");
            Console.WriteLine("  02 = SLAVE(从站)");
            Console.WriteLine("  03 = SNIFFER(侦听)");
            Console.Write("请输入模式(HEX/Q): ");
            var input = (Console.ReadLine() ?? string.Empty).Trim();

            if (input.Equals("Q", StringComparison.OrdinalIgnoreCase))
            {
                return -1;
            }

            if (TryReadHexByte(input, out var value) && value is >= 0x01 and <= 0x03)
            {
                Console.WriteLine($"已选择模式: 0x{value:X2} ({ModeName(value)})");
                return value;
            }
        }
    }

    private static RequestTemplate BuildTemplate(byte protocol, byte mode)
    {
        var command = (byte)0x01;
        var payload = protocol switch
        {
            0x01 => ParseHex("01 03 00 00 00 02 C4 0B"),
            0x02 => ParseHex("00 01 00 00 00 06 01 03 00 00 00 02"),
            0x03 => ParseHex("40 00 10 00 00 00 00 00"),
            0x04 => ParseHex("68 08 08 68 01 02 03 04 05 06 16"),
            0x05 => ParseHex("01 03 00 00 00 02"),
            0x06 => ParseHex("30 49 21"),
            _ => []
        };

        var note = protocol switch
        {
            0x01 => "固定模板: Modbus RTU 读保持寄存器",
            0x02 => "固定模板: Modbus TCP 读保持寄存器",
            0x03 => "固定模板: CANopen SDO 上传请求",
            0x04 => "固定模板: Profibus DP 示例请求帧",
            0x05 => "固定模板: MB+ 示例透传帧",
            0x06 => "固定模板: SDI-12 识别命令",
            _ => "固定模板"
        };

        return new RequestTemplate(protocol, mode, command, payload, note);
    }

    private async Task SendAndWaitAsync(TcpClient client, RequestTemplate request, CancellationToken token)
    {
        var frame = BuildFrame(request.Mode, request.Protocol, request.Command, request.Payload);
        PrintFrame("请求包", frame, ConsoleColor.Cyan);
        PrintColor($"[上位机控制] {request.Note}", ConsoleColor.Cyan);

        var waitTask = PrepareResponseWait(request.Protocol, request.Mode);
        await client.GetStream().WriteAsync(frame, token);
        await client.GetStream().FlushAsync(token);

        using var timeoutCts = new CancellationTokenSource(TimeSpan.FromSeconds(5));
        using var linked = CancellationTokenSource.CreateLinkedTokenSource(token, timeoutCts.Token);

        try
        {
            var response = await waitTask.WaitAsync(linked.Token);
            PrintFrame("回复包", response.RawFrame, ConsoleColor.Green);
        }
        catch (OperationCanceledException)
        {
            ClearPendingResponse();
            PrintColor("[下位机回复] 等待回复超时。", ConsoleColor.Red);
        }
    }

    private async Task ReceiveLoopAsync(TcpClient client, CancellationToken token)
    {
        var buffer = new byte[128];

        try
        {
            while (!token.IsCancellationRequested && client.Connected)
            {
                var read = await client.GetStream().ReadAsync(buffer, token);
                if (read <= 0)
                {
                    break;
                }

                ProcessIncomingBytes(buffer.AsSpan(0, read).ToArray());
            }
        }
        catch (OperationCanceledException)
        {
        }
        catch (IOException)
        {
        }
        catch (ObjectDisposedException)
        {
        }
    }

    private void ProcessIncomingBytes(byte[] data)
    {
        _rxBuffer.AddRange(data);

        while (_rxBuffer.Count >= 5)
        {
            var offset = FindHeader(_rxBuffer);
            if (offset < 0)
            {
                if (_rxBuffer.Count > 4)
                {
                    _rxBuffer.RemoveRange(0, _rxBuffer.Count - 4);
                }
                return;
            }

            if (offset > 0)
            {
                _rxBuffer.RemoveRange(0, offset);
            }

            if (_rxBuffer.Count < 13)
            {
                return;
            }

            var payloadLen = (_rxBuffer[9] << 8) | _rxBuffer[10];
            var frameLen = 13 + payloadLen;
            if (frameLen > 256)
            {
                _rxBuffer.RemoveAt(0);
                continue;
            }

            if (_rxBuffer.Count < frameLen)
            {
                return;
            }

            var frame = _rxBuffer.Take(frameLen).ToArray();
            _rxBuffer.RemoveRange(0, frameLen);

            var parsed = ParseFrame(frame);
            if (MatchesExpected(parsed))
            {
                lock (_responseLock)
                {
                    _pendingResponse?.TrySetResult(parsed);
                    _pendingResponse = null;
                    _expected = null;
                }
            }
        }
    }

    private Task<ProtocolFrame> PrepareResponseWait(byte protocol, byte mode)
    {
        lock (_responseLock)
        {
            _expected = new ExpectedResponse(protocol, mode);
            _pendingResponse = new TaskCompletionSource<ProtocolFrame>(TaskCreationOptions.RunContinuationsAsynchronously);
            return _pendingResponse.Task;
        }
    }

    private bool MatchesExpected(ProtocolFrame frame)
    {
        lock (_responseLock)
        {
            return _expected is not null &&
                   _expected.Protocol == frame.Protocol &&
                   _expected.Mode == frame.Mode;
        }
    }

    private void ClearPendingResponse()
    {
        lock (_responseLock)
        {
            _pendingResponse = null;
            _expected = null;
        }
    }

    private static int FindHeader(List<byte> data)
    {
        byte[] header = [0xAA, 0x55, 0xAA, 0x55, 0xAA];

        for (var i = 0; i <= data.Count - header.Length; i++)
        {
            var ok = true;
            for (var j = 0; j < header.Length; j++)
            {
                if (data[i + j] != header[j])
                {
                    ok = false;
                    break;
                }
            }

            if (ok)
            {
                return i;
            }
        }

        return -1;
    }

    private static byte[] BuildFrame(byte mode, byte protocol, byte command, byte[] payload)
    {
        payload ??= [];
        var frame = new byte[13 + payload.Length];
        frame[0] = 0xAA;
        frame[1] = 0x55;
        frame[2] = 0xAA;
        frame[3] = 0x55;
        frame[4] = 0xAA;
        frame[5] = 0x01;
        frame[6] = mode;
        frame[7] = protocol;
        frame[8] = command;
        frame[9] = (byte)((payload.Length >> 8) & 0xFF);
        frame[10] = (byte)(payload.Length & 0xFF);
        Buffer.BlockCopy(payload, 0, frame, 11, payload.Length);
        var crc = ComputeCrc(frame.AsSpan(5, 6 + payload.Length));
        frame[11 + payload.Length] = (byte)((crc >> 8) & 0xFF);
        frame[12 + payload.Length] = (byte)(crc & 0xFF);
        return frame;
    }

    private static ProtocolFrame ParseFrame(byte[] frame)
    {
        var payloadLen = (frame[9] << 8) | frame[10];
        var payload = frame.Skip(11).Take(payloadLen).ToArray();
        var recvCrc = (ushort)((frame[11 + payloadLen] << 8) | frame[12 + payloadLen]);
        var calcCrc = ComputeCrc(frame.AsSpan(5, 6 + payloadLen));
        return new ProtocolFrame(frame, frame[5], frame[6], frame[7], frame[8], payload, recvCrc, calcCrc, recvCrc == calcCrc);
    }

    private static ushort ComputeCrc(ReadOnlySpan<byte> data)
    {
        ushort crc = 0xFFFF;

        foreach (var value in data)
        {
            crc ^= value;
            for (var i = 0; i < 8; i++)
            {
                crc = (ushort)(((crc & 0x0001) != 0) ? ((crc >> 1) ^ 0xA001) : (crc >> 1));
            }
        }

        return crc;
    }

    private static byte[] ParseHex(string text)
    {
        var clean = new string(text.Where(static c => !char.IsWhiteSpace(c)).ToArray());
        var result = new byte[clean.Length / 2];
        for (var i = 0; i < result.Length; i++)
        {
            result[i] = Convert.ToByte(clean.Substring(i * 2, 2), 16);
        }
        return result;
    }

    private static bool TryReadHexByte(string text, out byte value)
    {
        value = 0;
        var clean = text.Trim();
        if (clean.StartsWith("0x", StringComparison.OrdinalIgnoreCase))
        {
            clean = clean[2..];
        }

        if (clean.Length == 0 || clean.Length > 2)
        {
            return false;
        }

        try
        {
            value = Convert.ToByte(clean, 16);
            return true;
        }
        catch
        {
            return false;
        }
    }

    private static void PrintFrame(string title, byte[] frame, ConsoleColor color)
    {
        var parsed = ParseFrame(frame);
        PrintColor($"[{title}]", color);
        PrintColor($"  报头: {ToHex(frame.Take(5).ToArray())}", color);
        PrintColor($"  版本: 0x{parsed.Version:X2}", color);
        PrintColor($"  模式: 0x{parsed.Mode:X2} ({ModeName(parsed.Mode)})", color);
        PrintColor($"  协议: 0x{parsed.Protocol:X2} ({ProtocolName(parsed.Protocol)})", color);
        PrintColor($"  命令: 0x{parsed.Command:X2} ({CommandName(parsed.Command)})", color);
        PrintColor($"  长度: {parsed.Payload.Length} 字节", color);
        PrintColor($"  数据协议报文: {ToHex(parsed.Payload)}", color);
        PrintColor($"  CRC: 计算=0x{parsed.CalculatedCrc:X4} 接收=0x{parsed.ReceivedCrc:X4} 结果={(parsed.CrcOk ? "通过" : "失败")}", color);
    }

    private static string ToHex(byte[] data) => BitConverter.ToString(data).Replace("-", " ", StringComparison.Ordinal);

    private static void PrintColor(string text, ConsoleColor color)
    {
        var old = Console.ForegroundColor;
        Console.ForegroundColor = color;
        Console.WriteLine(text);
        Console.ForegroundColor = old;
    }

    private static string ModeName(byte mode) => mode switch
    {
        0x01 => "MASTER(主站)",
        0x02 => "SLAVE(从站)",
        0x03 => "SNIFFER(侦听)",
        _ => "UNKNOWN"
    };

    private static string ProtocolName(byte protocol) => protocol switch
    {
        0x01 => "RTU",
        0x02 => "TCP",
        0x03 => "CANOPEN",
        0x04 => "PROFIBUS_DP",
        0x05 => "MB+",
        0x06 => "SDI-12",
        _ => "UNKNOWN"
    };

    private static string CommandName(byte command) => command switch
    {
        0x01 => "REQ_SEND",
        0x02 => "REQ_CONFIG",
        0x03 => "REQ_START",
        0x04 => "REQ_STOP",
        0x05 => "REQ_QUERY",
        0x10 => "REQ_HEARTBEAT",
        0x11 => "RSP_HEARTBEAT",
        0x81 => "RSP_ACK",
        0x82 => "RSP_NACK",
        0x83 => "RSP_DATA",
        0x84 => "RSP_STATUS",
        _ => "UNKNOWN"
    };
}

internal sealed record RequestTemplate(byte Protocol, byte Mode, byte Command, byte[] Payload, string Note);
internal sealed record ExpectedResponse(byte Protocol, byte Mode);
internal sealed record ProtocolFrame(byte[] RawFrame, byte Version, byte Mode, byte Protocol, byte Command, byte[] Payload, ushort ReceivedCrc, ushort CalculatedCrc, bool CrcOk);
