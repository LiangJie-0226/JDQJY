/**
 * @file main.cpp
 * @brief BoardSimulator 入口：解析命令行、创建板卡、输出通信日志并接受控制台命令。
 *
 * 使用步骤：
 *   1. 启动上位机 RelayTesterHost 并登录（工作台监听TCP端口，默认6000）；
 *   2. 运行 BoardSimulator --boards 3，模拟 1~3 号板卡接入；
 *   3. 在上位机工作台配置工位并开始试验，这里会打印完整的收发与指标生成过程。
 *
 * 运行期间可输入控制命令注入异常（help 查看全部），例如：
 *   fail 2 5,6       2号板卡后续的接触电阻(5)、吸合时间(6)超限
 *   invalid all 1    所有板卡的线圈阻抗无有效采样
 *   fault 1 0x0301   1号板卡当前任务以ADC故障中止
 *   drop 2 / link 2  断开 / 重连 2号板卡的TCP
 *   split all        所有板卡改为逐小片发送，验证上位机拆包
 */
#include "bacp_frame.h"
#include "board_simulator.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QList>
#include <QSet>
#include <QStringList>
#include <QTextStream>
#include <QThread>
#include <QTime>
#include <QTimer>

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <string>
#include <utility>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
QTextStream &out()
{
    static QTextStream stream(stdout);
    return stream;
}

/** @brief 输出一行带时间戳的日志并立即刷新，保证管道重定向时也能及时看到。 */
void print(const QString &line)
{
    out() << QTime::currentTime().toString(QStringLiteral("hh:mm:ss.zzz"))
          << ' ' << line << Qt::endl;
}

/** @brief 解析指标位列表，如 "5,6"；"-" 表示清空。 */
QSet<int> parseBits(const QString &text, bool *ok)
{
    QSet<int> bits;
    if (text == QLatin1String("-")) {
        *ok = true;
        return bits;
    }
    for (const QString &part : text.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        bool numberOk = false;
        const int bit = part.trimmed().toInt(&numberOk);
        if (!numberOk || bit < 0 || bit > 11) {
            *ok = false;
            return {};
        }
        bits.insert(bit);
    }
    *ok = true;
    return bits;
}

/** @brief 解析板卡列表："3" 表示 1~3 号，"1,3,5" 表示指定编号。 */
QList<int> parseBoards(const QString &text, bool *ok)
{
    QList<int> ids;
    bool numberOk = false;
    const int count = text.trimmed().toInt(&numberOk);
    if (numberOk) {
        for (int id = 1; id <= qBound(1, count, 8); ++id)
            ids.append(id);
        *ok = true;
        return ids;
    }
    for (const QString &part : text.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        const int id = part.trimmed().toInt(&numberOk);
        if (!numberOk || id < 1 || id > 8) {
            *ok = false;
            return {};
        }
        if (!ids.contains(id))
            ids.append(id);
    }
    *ok = true;
    return ids;
}

/** @brief 在独立线程中阻塞读取标准输入，避免等待键盘输入阻塞Qt事件循环。 */
class ConsoleReader : public QThread
{
    Q_OBJECT
public:
    using QThread::QThread;

signals:
    void lineReceived(const QString &line);
    void inputClosed();

protected:
    void run() override
    {
        std::string line;
        while (std::getline(std::cin, line))
            emit lineReceived(QString::fromLocal8Bit(QByteArray::fromStdString(line)));
        emit inputClosed();
    }
};
/** @brief 把一行控制台命令翻译为对模拟板卡的操作。 */
class Controller : public QObject
{
public:
    explicit Controller(QList<SimBoard *> boards, QObject *parent = nullptr)
        : QObject(parent)
        , m_boards(std::move(boards))
    {
    }

    /** @brief 执行一条命令；返回false表示请求退出程序。 */
    bool execute(const QString &line)
    {
        const QStringList tokens = line.simplified().split(QLatin1Char(' '),
                                                           Qt::SkipEmptyParts);
        if (tokens.isEmpty())
            return true;
        const QString command = tokens.first().toLower();
        if (command == QLatin1String("quit") || command == QLatin1String("exit"))
            return false;

        if (command == QLatin1String("help") || command == QLatin1String("?"))
            showHelp();
        else if (command == QLatin1String("status"))
            showStatus();
        else if (command == QLatin1String("fail") || command == QLatin1String("invalid"))
            setOutcome(command == QLatin1String("fail"), tokens);
        else if (command == QLatin1String("fault"))
            forEachTarget(tokens, [this, &tokens](SimBoard *board) {
                bool ok = tokens.size() <= 2;
                const quint16 code = quint16(tokens.size() > 2
                                                 ? tokens.at(2).toUInt(&ok, 16)
                                                 : quint32(0x0301U));
                if (ok)
                    board->injectFault(code);
                else
                    print(QStringLiteral("故障码需为十六进制，例如 0x0301"));
            });
        else if (command == QLatin1String("stop"))
            forEachTarget(tokens, [&tokens](SimBoard *board) {
                bool ok = false;
                const uint reason = tokens.size() > 2 ? tokens.at(2).toUInt(&ok)
                                                      : uint(1);
                board->requestStop(ok && reason >= 1U && reason <= 5U ? quint8(reason)
                                                                      : quint8(1));
            });
        else if (command == QLatin1String("drop"))
            forEachTarget(tokens, [](SimBoard *board) { board->dropLink(); });
        else if (command == QLatin1String("link"))
            forEachTarget(tokens, [](SimBoard *board) { board->open(); });
        else if (command == QLatin1String("mute"))
            forEachTarget(tokens, [](SimBoard *board) {
                board->setHeartbeatMuted(!board->isHeartbeatMuted());
            });
        else if (command == QLatin1String("split"))
            forEachTarget(tokens, [](SimBoard *board) {
                board->setFragmented(!board->isFragmented());
            });
        else if (command == QLatin1String("garbage"))
            forEachTarget(tokens, [](SimBoard *board) { sendGarbage(board); });
        else
            print(QStringLiteral("未知命令：%1（输入 help 查看）").arg(command));
        return true;
    }

    static void showHelp()
    {
        const char *const lines[] = {
            "控制命令（<目标> 为板卡号或 all）：",
            "  status                      显示各板卡链路与任务状态",
            "  fail <目标> <位列表|->       后续指标超限；位列表如 5,6，\"-\" 表示清除",
            "  invalid <目标> <位列表|->    后续指标无有效采样（valid=0）",
            "  fault <目标> [故障码]        立即以故障中止当前任务，默认 0x0301",
            "  stop <目标> [原因]           等同收到 STOP_TEST；原因 1用户 2断线 3电源 4超时，默认 1",
            "  drop <目标> / link <目标>   断开 / 立即重连TCP（drop 后按 --reconnect 自动重连）",
            "  mute <目标>                 停发或恢复心跳",
            "  split <目标>                切换逐小片发送，验证上位机拆包",
            "  garbage <目标>              发送非BACP字节和坏CRC帧，验证上位机重同步",
            "  quit                        退出",
            "指标位：0线圈功率 1线圈阻抗 2吸合电压 3保持电压 4释放电压 5接触电阻",
            "        6吸合时间 7释放时间 8吸合回跳 9吸合断开 10释放断开 11释放回跳"
        };
        for (const char *line : lines)
            print(QString::fromUtf8(line));
    }

private:
    /** @brief 解析命令中的目标板卡并逐块执行；用法不完整时给出提示。 */
    void forEachTarget(const QStringList &tokens,
                       const std::function<void(SimBoard *)> &action)
    {
        if (tokens.size() < 2) {
            print(QStringLiteral("用法：%1 <板卡号|all> ...").arg(tokens.first()));
            return;
        }
        for (SimBoard *board : select(tokens.at(1)))
            action(board);
    }

    QList<SimBoard *> select(const QString &target) const
    {
        if (target.toLower() == QLatin1String("all"))
            return m_boards;
        bool ok = false;
        const int id = target.toInt(&ok);
        for (SimBoard *board : m_boards) {
            if (ok && board->boardId() == id)
                return QList<SimBoard *>{board};
        }
        print(QStringLiteral("没有编号为 %1 的板卡").arg(target));
        return {};
    }

    void setOutcome(bool fail, const QStringList &tokens)
    {
        if (tokens.size() < 3) {
            print(QStringLiteral("用法：%1 <板卡号|all> <指标位列表|->").arg(tokens.first()));
            return;
        }
        bool ok = false;
        const QSet<int> bits = parseBits(tokens.at(2), &ok);
        if (!ok) {
            print(QStringLiteral("指标位需为 0~11，例如 5,6；\"-\" 表示清除"));
            return;
        }
        for (SimBoard *board : select(tokens.at(1))) {
            QSet<int> failBits = board->failBits();
            QSet<int> invalidBits = board->invalidBits();
            (fail ? failBits : invalidBits) = bits;
            board->setMetricOutcome(failBits, invalidBits);
        }
    }

    void showStatus() const
    {
        for (const SimBoard *board : m_boards)
            print(board->statusText());
    }

    /** @brief 发送不含同步字的垃圾字节和一帧CRC错误的心跳，上位机应全部丢弃。 */
    static void sendGarbage(SimBoard *board)
    {
        bacp::Frame heartbeat;
        heartbeat.command = bacp::Heartbeat;
        heartbeat.flags = bacp::AckRequired;
        heartbeat.param[0] = quint8(board->boardId());
        QByteArray corrupted = bacp::pack(heartbeat);
        const qsizetype last = corrupted.size() - 1;
        corrupted[last] = char(quint8(corrupted.at(last)) ^ 0x5AU);
        board->sendRaw(QByteArrayLiteral("##not-bacp##") + corrupted);
    }

    QList<SimBoard *> m_boards;
};

/** @brief 把指标位集合排成升序逗号列表，空集合显示为“-”。 */
QString bitsText(const QSet<int> &bits)
{
    if (bits.isEmpty())
        return QStringLiteral("-");
    QList<int> ordered = bits.values();
    std::sort(ordered.begin(), ordered.end());
    QStringList texts;
    for (int bit : ordered)
        texts.append(QString::number(bit));
    return texts.join(QLatin1Char(','));
}

/** @brief 读取整数型命令行参数，格式非法时回落到默认值。 */
int intValue(const QCommandLineParser &parser, const QString &name, int fallback)
{
    bool ok = false;
    const int value = parser.value(name).toInt(&ok);
    return ok ? value : fallback;
}

/** @brief 运行期输出开关，决定哪些板卡日志显示到控制台。 */
struct LogFlags {
    bool heartbeat = false;
    bool metrics = false;
    bool hex = false;
};

QString boardPrefix(int boardId)
{
    return QStringLiteral("[B%1]").arg(boardId, 2, 10, QLatin1Char('0'));
}

/** @brief 创建全部模拟板卡并把它们的日志接到控制台。 */
QList<SimBoard *> createBoards(QCoreApplication &app, const SimBoardOptions &common,
                               const QList<int> &boardIds,
                               int staggerMs, const LogFlags &flags, const QSet<int> &failBits,
                               const QSet<int> &invalidBits)
{
    QList<SimBoard *> boards;
    int index = 0;
    for (int id : boardIds) {
        SimBoardOptions options = common;
        options.boardId = id;
        options.connectDelayMs = staggerMs * index;
        ++index;

        auto *board = new SimBoard(options, &app);
        board->setMetricOutcome(failBits, invalidBits);
        const QString prefix = boardPrefix(id);
        QObject::connect(board, &SimBoard::logMessage, &app, [prefix](const QString &text) {
            print(prefix + QLatin1Char(' ') + text);
        });
        QObject::connect(board, &SimBoard::heartbeatTraced, &app, [prefix, flags](const QString &text) {
            if (flags.heartbeat)
                print(prefix + QLatin1Char(' ') + text);
        });
        QObject::connect(board, &SimBoard::metricTraced, &app, [prefix, flags](const QString &text) {
            if (flags.metrics)
                print(prefix + QLatin1Char(' ') + text);
        });
        const auto traceHex = [prefix, flags](const char *direction, const bacp::Frame &frame) {
            if (!flags.hex)
                return;
            print(prefix + QStringLiteral("      ") + QString::fromLatin1(direction)
                  + QLatin1Char(' ') + bacp::commandName(frame.command)
                  + QStringLiteral("  ")
                  + QString::fromLatin1(bacp::pack(frame).toHex(' ').toUpper()));
        };
        QObject::connect(board, &SimBoard::frameReceived, &app,
                         [traceHex](const bacp::Frame &frame) { traceHex("RX", frame); });
        QObject::connect(board, &SimBoard::frameSent, &app,
                         [traceHex](const bacp::Frame &frame) { traceHex("TX", frame); });
        boards.append(board);
    }
    return boards;
}
} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("BoardSimulator"));
    app.setApplicationVersion(QStringLiteral("1.0.0"));
#ifdef Q_OS_WIN
    /* 控制台按UTF-8解释输出，保证中文日志在Windows终端中不乱码。 */
    SetConsoleOutputCP(CP_UTF8);
#endif
    out().setEncoding(QStringConverter::Utf8);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral(
        "下位机板卡模拟器：模拟嵌入式客户端接入上位机并生成继电器试验数据。\n"
        "先启动 RelayTesterHost 并登录，再运行本程序；运行期间输入 help 查看控制命令。"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOptions({
        {QStringLiteral("host"), QStringLiteral("上位机TCP服务端地址。"),
         QStringLiteral("ip"), QStringLiteral("127.0.0.1")},
        {QStringLiteral("port"), QStringLiteral("上位机TCP服务端端口。"),
         QStringLiteral("port"), QStringLiteral("6000")},
        {QStringLiteral("boards"),
         QStringLiteral("模拟的板卡：3 表示 1~3 号，1,3,5 表示指定编号。"),
         QStringLiteral("list"), QStringLiteral("1")},
        {QStringLiteral("heartbeat"), QStringLiteral("心跳周期（毫秒）。"),
         QStringLiteral("ms"), QStringLiteral("2000")},
        {QStringLiteral("reconnect"), QStringLiteral("断线重连周期（毫秒）。"),
         QStringLiteral("ms"), QStringLiteral("2000")},
        {QStringLiteral("no-reconnect"), QStringLiteral("断线后不自动重连。")},
        {QStringLiteral("stagger"),
         QStringLiteral("相邻板卡首次连接的间隔（毫秒）。"),
         QStringLiteral("ms"), QStringLiteral("0")},
        {QStringLiteral("step-ms"), QStringLiteral("计划步骤间隔（毫秒）。"),
         QStringLiteral("ms"), QStringLiteral("40")},
        {QStringLiteral("phase-ms"),
         QStringLiteral("单轮内各测量阶段（触点/线圈/吸合/释放）的间隔（毫秒）。"),
         QStringLiteral("ms"), QStringLiteral("0")},
        {QStringLiteral("metric-gap-ms"),
         QStringLiteral("相邻指标帧的间隔（毫秒）；0 表示每个测量阶段成批发送。"),
         QStringLiteral("ms"), QStringLiteral("0")},
        {QStringLiteral("cycle-delay"),
         QStringLiteral("老化轮次间隔上限（毫秒）；-1 表示按下发的 cycleDelayMs。"),
         QStringLiteral("ms"), QStringLiteral("-1")},
        {QStringLiteral("cycles"), QStringLiteral("老化轮次覆盖；0 表示按计划轮次。"),
         QStringLiteral("n"), QStringLiteral("0")},
        {QStringLiteral("sweep-timeout"),
         QStringLiteral("步进模式等待 STEP_SEQUENCE_END 的超时（毫秒）。"),
         QStringLiteral("ms"), QStringLiteral("120000")},
        {QStringLiteral("amc-not-ready"),
         QStringLiteral("前 N 次综合校验返回“AMC快照未就绪”，验证上位机重试。"),
         QStringLiteral("n"), QStringLiteral("0")},
        {QStringLiteral("validate-fail"),
         QStringLiteral("综合校验固定返回的失败错误码；0 表示按实际快照校验。"),
         QStringLiteral("code"), QStringLiteral("0")},
        {QStringLiteral("power-handshake"),
         QStringLiteral("执行到设压步骤时先发 POWER_REQUEST（当前固件未启用，仅额定/老化模式）。")},
        {QStringLiteral("fail"), QStringLiteral("启动即超限的指标位，如 5,6。"),
         QStringLiteral("bits"), QString()},
        {QStringLiteral("invalid"),
         QStringLiteral("启动即无有效采样的指标位，如 1。"),
         QStringLiteral("bits"), QString()},
        {QStringLiteral("seed"), QStringLiteral("指标数据随机种子；0 表示由板卡ID推导。"),
         QStringLiteral("n"), QStringLiteral("0")},
        {QStringLiteral("drop-after"),
         QStringLiteral("启动指定毫秒后把全部板卡断线一次，用于验证重连。"),
         QStringLiteral("ms"), QStringLiteral("0")},
        {QStringLiteral("continue-on-host-disconnect"),
         QStringLiteral("模拟断线后继续执行的板卡，用于验证客户端重启接管。")},
        {QStringLiteral("heartbeat-log"), QStringLiteral("显示心跳收发行。")},
        {QStringLiteral("metrics"), QStringLiteral("显示逐项指标行。")},
        {QStringLiteral("hex"), QStringLiteral("显示每一帧的十六进制原文。")},
        {QStringLiteral("no-input"), QStringLiteral("不读取控制台命令。")}
    });
    parser.process(app);

    SimBoardOptions common;
    common.host = parser.value(QStringLiteral("host"));
    common.port = quint16(intValue(parser, QStringLiteral("port"), 6000));
    common.heartbeatMs = intValue(parser, QStringLiteral("heartbeat"), 2000);
    common.reconnectMs = parser.isSet(QStringLiteral("no-reconnect"))
                             ? 0
                             : intValue(parser, QStringLiteral("reconnect"), 2000);
    common.stepDelayMs = intValue(parser, QStringLiteral("step-ms"), 40);
    common.phaseDelayMs = intValue(parser, QStringLiteral("phase-ms"), 0);
    common.metricGapMs = intValue(parser, QStringLiteral("metric-gap-ms"), 0);
    common.cycleDelayCapMs = intValue(parser, QStringLiteral("cycle-delay"), -1);
    common.cycleCountOverride =
        quint16(intValue(parser, QStringLiteral("cycles"), 0));
    common.sweepTimeoutMs = intValue(parser, QStringLiteral("sweep-timeout"), 120000);
    common.amcNotReadyTimes = intValue(parser, QStringLiteral("amc-not-ready"), 0);
    common.validateErrorCode =
        quint16(intValue(parser, QStringLiteral("validate-fail"), 0));
    common.continueOnHostDisconnect = parser.isSet(QStringLiteral("continue-on-host-disconnect"));
    common.powerHandshake = parser.isSet(QStringLiteral("power-handshake"));
    common.randomSeed = quint32(intValue(parser, QStringLiteral("seed"), 0));

    bool ok = false;
    const QList<int> boardIds = parseBoards(parser.value(QStringLiteral("boards")), &ok);
    const QSet<int> failBits = parseBits(parser.value(QStringLiteral("fail")), &ok);
    const QSet<int> invalidBits = parseBits(parser.value(QStringLiteral("invalid")), &ok);
    if (!ok || boardIds.isEmpty()) {
        print(QStringLiteral("参数无效：--boards 取 1~8 或其逗号列表，--fail/--invalid 取 0~11 或其逗号列表。"));
        return 2;
    }

    LogFlags flags;
    flags.heartbeat = parser.isSet(QStringLiteral("heartbeat-log"));
    flags.metrics = parser.isSet(QStringLiteral("metrics"));
    flags.hex = parser.isSet(QStringLiteral("hex"));

    const int staggerMs = intValue(parser, QStringLiteral("stagger"), 0);
    const QList<SimBoard *> boards =
        createBoards(app, common, boardIds, staggerMs, flags, failBits, invalidBits);
    Controller controller(boards);

    QStringList idTexts;
    for (int id : boardIds)
        idTexts.append(QString::number(id));
    print(QStringLiteral("BoardSimulator 已启动：板卡 [%1]，目标上位机 %2:%3")
              .arg(idTexts.join(QLatin1Char(',')), common.host).arg(int(common.port)));
    if (boardIds.size() < 8) {
        print(QStringLiteral("本次只模拟 %1 块板卡，其余工位不会上线；需要全部 8 个工位时使用 --boards 8。")
                  .arg(int(boardIds.size())));
    }
    print(QStringLiteral("指标异常 fail=[%1] invalid=[%2]；运行期电源握手=%3")
              .arg(bitsText(failBits), bitsText(invalidBits),
                   common.powerHandshake ? QStringLiteral("开") : QStringLiteral("关")));
    print(QStringLiteral("输入 help 查看控制命令；Ctrl+C 退出。"));

    for (SimBoard *board : boards)
        board->open();

    const int dropAfterMs = intValue(parser, QStringLiteral("drop-after"), 0);
    if (dropAfterMs > 0) {
        QTimer::singleShot(dropAfterMs, &app, [boards] {
            print(QStringLiteral("模拟断线：断开全部板卡一次"));
            for (SimBoard *board : boards)
                board->dropLink();
        });
    }

    /*
     * 读线程阻塞在标准输入上，退出时无法唤醒；因此有读线程时直接结束进程，
     * 不再执行对象析构（套接字由系统回收）。
     */
    ConsoleReader *reader = nullptr;
    if (!parser.isSet(QStringLiteral("no-input"))) {
        reader = new ConsoleReader(&app);
        QObject::connect(reader, &ConsoleReader::lineReceived, &app,
                         [&controller](const QString &line) {
                             if (!controller.execute(line))
                                 QCoreApplication::quit();
                         });
        QObject::connect(reader, &ConsoleReader::inputClosed, &app, [] {
            print(QStringLiteral("标准输入已关闭：无法再输入控制命令（板卡模拟不受影响）。"));
            print(QStringLiteral("需要交互时，请在命令行直接运行本程序；在 Qt Creator 中则于"));
            print(QStringLiteral("“项目 → 运行”勾选“在终端中运行”后重新启动。"));
        });
        reader->start();
    }

    const int exitCode = app.exec();
    out().flush();
    if (reader != nullptr) {
#ifdef Q_OS_WIN
        /* 不用 std::_Exit：本项目 MinGW 工具链（MSVCRT 运行库）下它无法链接。 */
        ::ExitProcess(exitCode);
#else
        std::_Exit(exitCode);
#endif
    }
    return exitCode;
}

#include "main.moc"
