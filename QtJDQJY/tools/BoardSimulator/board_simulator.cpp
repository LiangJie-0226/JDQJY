/**
 * @file board_simulator.cpp
 * @brief 模拟板卡实现：TCP链路、命令应答和按冻结计划推进的试验状态机。
 */
#include "board_simulator.h"

#include <QTcpSocket>

#include <QStringList>
#include <algorithm>
#include <utility>

namespace {
constexpr int kFragmentSize = 2;   ///< 分片发送时每次写入的字节数。
constexpr int kFragmentGapMs = 1;  ///< 分片发送的间隔。

// STATE_CHANGED 状态值，与固件 bus_relay_test_state_t 一致。
constexpr quint8 kStateLoadConfig = 1U;
constexpr quint8 kStateSafetyCheck = 3U;
constexpr quint8 kStateRunTest = 6U;
constexpr quint8 kStateFinalize = 8U;
constexpr quint8 kStateCompleted = 9U;
constexpr quint8 kStateFault = 10U;

// 故障码，与固件 bus_relay_fault_code_t 一致。
constexpr quint16 kFaultPlan = 0x0102U;
constexpr quint16 kFaultPowerFailed = 0x0201U;
constexpr quint16 kFaultPowerTimeout = 0x0202U;
constexpr quint16 kFaultDisconnected = 0x0501U;
constexpr quint16 kFaultUserStop = 0x0502U;
constexpr quint16 kFaultInternal = 0x0601U;

// STOP_TEST 原因码，与固件 bus_relay_stop_reason_t 一致。
constexpr quint8 kStopUser = 1U;
constexpr quint8 kStopDisconnect = 2U;
constexpr quint8 kStopPowerFailed = 3U;
constexpr quint8 kStopActionTimeout = 4U;

// TEST_FINISHED 结果，与固件 bus_relay_metric_result_t 一致。
constexpr quint8 kResultPass = 1U;
constexpr quint8 kResultAborted = 3U;
constexpr quint8 kResultFault = 4U;
constexpr quint8 kSeverityAbort = 2U;

// START_TEST 投递结果，与固件 bus_relay_submit_result_t 一致。
constexpr quint8 kSubmitAccepted = 0U;
constexpr quint8 kSubmitDuplicate = 1U;

QString hex16(quint16 value)
{
    return QStringLiteral("0x")
           + QString::number(value, 16).rightJustified(4, QLatin1Char('0')).toUpper();
}

QString hex32(quint32 value)
{
    return QStringLiteral("0x")
           + QString::number(value, 16).rightJustified(8, QLatin1Char('0')).toUpper();
}

QString modeName(quint8 mode)
{
    switch (mode) {
    case 1U: return QStringLiteral("step-up");
    case 2U: return QStringLiteral("rated");
    case 3U: return QStringLiteral("aging");
    default: return QStringLiteral("mode%1").arg(int(mode));
    }
}

QString resultName(quint8 result)
{
    switch (result) {
    case kResultPass: return QStringLiteral("PASS");
    case kResultAborted: return QStringLiteral("ABORTED");
    case kResultFault: return QStringLiteral("FAULT");
    default: return QStringLiteral("result%1").arg(int(result));
    }
}

QString phaseName(SimBoard::Phase phase)
{
    switch (phase) {
    case SimBoard::Phase::Idle: return QStringLiteral("idle");
    case SimBoard::Phase::Running: return QStringLiteral("running");
    case SimBoard::Phase::AwaitingPower: return QStringLiteral("waiting POWER_APPLIED");
    case SimBoard::Phase::AwaitingSequenceEnd:
        return QStringLiteral("waiting STEP_SEQUENCE_END");
    case SimBoard::Phase::Finalizing: return QStringLiteral("finalizing");
    }
    return QString();
}

/** @brief 按上位机 resultRecordChannel 的命名规则给出通道名。 */
QString channelName(quint8 itemBit, quint8 channel)
{
    if (channel == bacp::kChannelGlobal)
        return QStringLiteral("ALL");
    if (itemBit == 3U) {
        if (channel == bacp::kChannelRangeLow)
            return QStringLiteral("LO");
        if (channel == bacp::kChannelRangeHigh)
            return QStringLiteral("HI");
    }
    if (itemBit == 5U) {
        return QStringLiteral("%1%2")
            .arg((channel & 1U) != 0U ? QStringLiteral("NC") : QStringLiteral("NO"))
            .arg(int(channel / 2U) + 1);
    }
    return QStringLiteral("G%1").arg(int(channel) + 1);
}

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

/** @brief 按固件 cleanup 段的映射把停止原因换成故障码。 */
quint16 stopFaultCode(quint8 reason)
{
    switch (reason) {
    case kStopDisconnect: return kFaultDisconnected;
    case kStopPowerFailed: return kFaultPowerFailed;
    case kStopActionTimeout: return kFaultPowerTimeout;
    case kStopUser: return kFaultUserStop;
    default: return kFaultInternal;
    }
}
} // namespace

SimBoard::SimBoard(const SimBoardOptions &options, QObject *parent)
    : QObject(parent)
    , m_options(options)
    , m_metrics(options.randomSeed != 0U
                     ? options.randomSeed
                     : quint32(options.boardId) * 2654435761U + 12345U)
{
    m_elapsed.start();
    m_amcNotReadyLeft = qMax(0, options.amcNotReadyTimes);
    m_socket = new QTcpSocket(this);
    m_socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);

    connect(m_socket, &QTcpSocket::connected, this, &SimBoard::onConnected);
    connect(m_socket, &QTcpSocket::disconnected, this, &SimBoard::onDisconnected);
    connect(m_socket, &QTcpSocket::readyRead, this, &SimBoard::onReadyRead);
    connect(m_socket, &QTcpSocket::errorOccurred, this, &SimBoard::onSocketError);

    for (QTimer *timer : {&m_heartbeat, &m_reconnect, &m_step, &m_metricPacer,
                          &m_fragmentPump, &m_timeout}) {
        timer->setSingleShot(true);
    }
    connect(&m_heartbeat, &QTimer::timeout, this, &SimBoard::sendHeartbeat);
    connect(&m_reconnect, &QTimer::timeout, this, &SimBoard::connectNow);
    connect(&m_step, &QTimer::timeout, this, &SimBoard::runScheduled);
    connect(&m_metricPacer, &QTimer::timeout, this, &SimBoard::pumpMetrics);
    connect(&m_fragmentPump, &QTimer::timeout, this, &SimBoard::pumpFragments);
    connect(&m_timeout, &QTimer::timeout, this, &SimBoard::onTimeout);
}

SimBoard::~SimBoard()
{
    m_wanted = false;
    m_autoReconnect = false;
    for (QTimer *timer : {&m_heartbeat, &m_reconnect, &m_step, &m_metricPacer,
                          &m_fragmentPump, &m_timeout}) {
        timer->stop();
    }
    m_socket->abort();
}

void SimBoard::open()
{
    m_wanted = true;
    m_autoReconnect = m_options.reconnectMs > 0;
    if (m_linkUp || m_reconnect.isActive()
        || m_socket->state() == QAbstractSocket::ConnectingState) {
        return;
    }
    if (m_options.connectDelayMs > 0 && !m_connectDelayed) {
        m_connectDelayed = true;
        QTimer::singleShot(m_options.connectDelayMs, this, &SimBoard::connectNow);
        return;
    }
    connectNow();
}

void SimBoard::close()
{
    m_wanted = false;
    m_autoReconnect = false;
    m_reconnect.stop();
    m_socket->disconnectFromHost();
}

void SimBoard::dropLink()
{
    if (m_linkUp)
        m_socket->disconnectFromHost();
}

void SimBoard::setMetricOutcome(const QSet<int> &failBits, const QSet<int> &invalidBits)
{
    m_metrics.setOutcome(failBits, invalidBits);
    logLine(QStringLiteral("metric outcome set: fail=[%1] invalid=[%2]")
                .arg(bitsText(failBits), bitsText(invalidBits)));
}

void SimBoard::setFragmented(bool enabled)
{
    m_fragmented = enabled;
    logLine(QStringLiteral("fragmented TX %1").arg(enabled ? QStringLiteral("on")
                                                           : QStringLiteral("off")));
}

void SimBoard::setHeartbeatMuted(bool muted)
{
    m_heartbeatMuted = muted;
    logLine(QStringLiteral("heartbeat %1").arg(muted ? QStringLiteral("muted")
                                                     : QStringLiteral("resumed")));
}

void SimBoard::requestStop(quint8 reason)
{
    abortTask(reason);
}

void SimBoard::injectFault(quint16 faultCode)
{
    if (m_activeTaskId == 0U) {
        logLine(QStringLiteral("inject fault skipped: no active task"));
        return;
    }
    logLine(QStringLiteral("inject fault %1 into task %2")
                .arg(hex16(faultCode)).arg(m_activeTaskId));
    m_pendingFault = faultCode;
    cancelScheduled();
    m_timeout.stop();
    m_phase = Phase::Running;
    finalize();
}

void SimBoard::sendRaw(const QByteArray &bytes)
{
    writeBytes(bytes);
    logLine(QStringLiteral("TX raw %1 bytes").arg(int(bytes.size())));
}

QString SimBoard::statusText() const
{
    const QString link = m_linkUp ? QStringLiteral("connected")
                                  : (m_wanted ? QStringLiteral("offline")
                                              : QStringLiteral("closed"));
    QString text = QStringLiteral("#%1 link=%2 task=%3 ")
                       .arg(m_options.boardId, 2, 10, QLatin1Char('0'))
                       .arg(link)
                       .arg(m_activeTaskId);
    if (m_activeTaskId == 0U) {
        text += QStringLiteral("idle");
    } else {
        text += QStringLiteral("%1 %2 step %3/%4 cycle %5/%6")
                    .arg(modeName(m_mode), phaseName(m_phase))
                    .arg(m_planIndex + 1)
                    .arg(int(m_plan.steps.size()))
                    .arg(m_completedCycles)
                    .arg(m_cycleTotal > 0 ? m_cycleTotal : 1);
    }
    text += QStringLiteral(" metrics=%1 fail=[%2] invalid=[%3]")
                .arg(m_metricsSent)
                .arg(bitsText(m_metrics.failBits()), bitsText(m_metrics.invalidBits()));
    if (m_fragmented)
        text += QStringLiteral(" fragmented");
    if (m_heartbeatMuted)
        text += QStringLiteral(" muted");
    return text;
}

void SimBoard::connectNow()
{
    if (!m_wanted || m_linkUp)
        return;
    logLine(QStringLiteral("connecting %1:%2")
                .arg(m_options.host).arg(int(m_options.port)));
    m_socket->connectToHost(m_options.host, m_options.port);
}

void SimBoard::linkLost()
{
    if (m_linkUp) {
        m_linkUp = false;
        m_heartbeat.stop();
        m_fragmentPump.stop();
        m_metricPacer.stop();
        m_chunks.clear();
        m_metricQueue.clear();
        logLine(QStringLiteral("link lost"));
        if (m_activeTaskId != 0U && !m_options.continueOnHostDisconnect) {
            /* 断线安全收尾：固件以 STOP(DISCONNECT) 中止任务，此时帧已无法送达上位机。 */
            logLine(QStringLiteral("task %1 aborted locally (link lost)").arg(m_activeTaskId));
            const quint32 taskId = m_activeTaskId;
            cancelScheduled();
            m_timeout.stop();
            m_activeTaskId = 0U;
            m_phase = Phase::Idle;
            emit taskStateChanged();
            emit taskFinished(taskId, kResultAborted, m_completedCycles);
        }
        emit linkChanged();
    }
    if (m_wanted && m_autoReconnect && !m_reconnect.isActive()) {
        logLine(QStringLiteral("reconnect in %1 ms").arg(m_options.reconnectMs));
        m_reconnect.start(qMax(1, m_options.reconnectMs));
    }
}

void SimBoard::onConnected()
{
    m_linkUp = true;
    m_reconnect.stop();
    m_assembler.reset();
    m_hbSequence = 0U;
    m_loggedCrcErrors = 0U;
    logLine(QStringLiteral("connected to %1:%2")
                .arg(m_options.host).arg(int(m_options.port)));
    emit linkChanged();
    m_heartbeat.start(qMax(1, m_options.heartbeatMs));
    sendHeartbeat();
}

void SimBoard::onDisconnected()
{
    linkLost();
}

void SimBoard::onSocketError(QAbstractSocket::SocketError error)
{
    if (error == QAbstractSocket::RemoteHostClosedError) {
        logLine(QStringLiteral("link closed by host"));
        return;
    }
    logLine(QStringLiteral("socket error %1: %2").arg(int(error)).arg(m_socket->errorString()));
    if (m_socket->state() == QAbstractSocket::UnconnectedState)
        linkLost();
}

void SimBoard::onReadyRead()
{
    m_assembler.feed(m_socket->readAll());
    const QList<bacp::Frame> frames = m_assembler.takeFrames();
    for (const bacp::Frame &frame : frames)
        handleFrame(frame);
    if (m_assembler.crcErrors() != m_loggedCrcErrors) {
        m_loggedCrcErrors = m_assembler.crcErrors();
        logLine(QStringLiteral("RX %1 frame(s) failed CRC, dropped %2 bytes so far")
                    .arg(m_loggedCrcErrors).arg(m_assembler.droppedBytes()));
    }
}

void SimBoard::handleFrame(const bacp::Frame &frame)
{
    emit frameReceived(frame);
    switch (frame.command) {
    case bacp::HeartbeatAck:
        emit heartbeatTraced(QStringLiteral("RX HEARTBEAT_ACK seq=%1").arg(int(frame.sequence)));
        return;
    case bacp::SetTestConfig:
        applyTestConfig(frame);
        return;
    case bacp::SetTestPlan:
        applyTestPlan(frame);
        return;
    case bacp::ValidateConfig:
        handleValidate(frame);
        return;
    case bacp::StartTest:
        handleStart(frame);
        return;
    case bacp::StopTest:
        handleStop(frame);
        return;
    case bacp::GetTestStatus:
        handleStatusQuery(frame);
        return;
    case bacp::PowerApplied:
        handlePowerApplied(frame);
        return;
    case bacp::StepSequenceEnd:
        handleSequenceEnd(frame);
        return;
    default:
        logLine(QStringLiteral("RX %1 (%2 bytes, unsupported)")
                    .arg(bacp::commandName(frame.command), int(frame.payload.size())));
        return;
    }
}

void SimBoard::applyTestConfig(const bacp::Frame &frame)
{
    const bacp::PayloadReader p(frame.payload);
    const bool accepted = p.size() >= 68
                          && p.size() == 68 + qsizetype(p.u8(62)) * 16
                          && p.u16(4) == 1U
                          && bacp::crc32(frame.payload.first(p.size() - 4)) == p.u32(p.size() - 4);
    if (!accepted) {
        m_config.valid = false;
        logLine(QStringLiteral("RX SET_TEST_CONFIG rejected: %1 bytes").arg(int(p.size())));
        return;
    }

    m_config.valid = true;
    m_config.taskId = p.u32(0);
    m_config.mode = p.u8(6);
    m_config.contactGroups = p.u8(7);
    m_config.templateId = p.u32(8);
    m_config.testCaseId = p.u32(12);
    m_config.enabledMetricMask = p.u16(16);
    m_config.requiredMetricMask = p.u16(18);
    m_config.startVoltageMv = p.i32(20);
    m_config.maxVoltageMv = p.i32(24);
    m_config.stepVoltageMv = p.i32(28);
    m_config.ratedVoltageMv = p.i32(32);
    m_config.stableTimeMs = p.u32(40);
    /* cycle_delay_ms 为0时沿用固件缺省值500ms。 */
    m_config.cycleDelayMs = p.u32(44) != 0U ? p.u32(44) : 500U;
    m_config.actionTimeoutMs = p.u32(56);
    m_config.cycleCount = p.u16(60);
    m_config.crc32 = p.u32(p.size() - 4);

    logLine(QStringLiteral("RX SET_TEST_CONFIG task=%1 mode=%2 start=%3mV max=%4mV step=%5mV "
                           "rated=%6mV cycles=%7 delay=%8ms crc=%9")
                .arg(m_config.taskId)
                .arg(int(m_config.mode))
                .arg(m_config.startVoltageMv)
                .arg(m_config.maxVoltageMv)
                .arg(m_config.stepVoltageMv)
                .arg(m_config.ratedVoltageMv)
                .arg(int(m_config.cycleCount))
                .arg(m_config.cycleDelayMs)
                .arg(hex32(m_config.crc32)));
}

void SimBoard::applyTestPlan(const bacp::Frame &frame)
{
    const bacp::PayloadReader p(frame.payload);
    const int stepCount = int(p.u8(6));
    const bool accepted = p.size() >= 16 && stepCount >= 1 && stepCount <= 32
                          && p.size() == 12 + qsizetype(stepCount) * 16 + 4
                          && p.u16(4) == 1U
                          && bacp::crc32(frame.payload.first(p.size() - 4)) == p.u32(p.size() - 4);
    if (!accepted) {
        m_plan.valid = false;
        logLine(QStringLiteral("RX SET_TEST_PLAN rejected: %1 bytes, %2 steps")
                    .arg(int(p.size())).arg(stepCount));
        return;
    }

    m_plan = TestPlan{};
    m_plan.valid = true;
    m_plan.taskId = p.u32(0);
    m_plan.mode = frame.param[0];
    m_plan.cycleFirst = p.u8(8);
    m_plan.cycleLast = p.u8(9);
    m_plan.cycleCount = p.u16(10);
    m_plan.crc32 = p.u32(p.size() - 4);
    for (int index = 0; index < stepCount; ++index) {
        const qsizetype base = 12 + qsizetype(index) * 16;
        PlanStep step;
        step.order = p.u8(base);
        step.action = p.u8(base + 1);
        step.owner = p.u8(base + 2);
        step.flags = p.u8(base + 3);
        step.state = p.u8(base + 4);
        step.argument0 = p.i32(base + 8);
        step.argument1 = p.i32(base + 12);
        m_plan.steps.append(step);
    }

    logLine(QStringLiteral("RX SET_TEST_PLAN task=%1 mode=%2 steps=%3 cycle=%4..%5 x%6 crc=%7")
                .arg(m_plan.taskId)
                .arg(int(m_plan.mode))
                .arg(stepCount)
                .arg(int(m_plan.cycleFirst))
                .arg(int(m_plan.cycleLast))
                .arg(int(m_plan.cycleCount))
                .arg(hex32(m_plan.crc32)));
}

void SimBoard::handleValidate(const bacp::Frame &frame)
{
    const bacp::PayloadReader p(frame.payload);
    const quint32 taskId = p.u32(0);
    const quint32 configCrc = p.u32(4);
    ++m_validateRequests;

    quint16 errorCode = 0U;
    quint32 detail = 0U;
    if (!m_config.valid) {
        errorCode = 1U;
    } else if (configCrc != m_config.crc32) {
        errorCode = 2U;
    } else if (!m_plan.valid) {
        errorCode = 3U;
    } else if (m_plan.taskId != taskId || m_config.taskId != taskId) {
        /* 上位机 VALIDATE_CONFIG 的 param[0] 不携带模式，与固件一致只核对任务号。 */
        errorCode = 5U;
    } else if (m_options.validateErrorCode != 0U) {
        errorCode = m_options.validateErrorCode;
        detail = 0U;
    } else if (m_amcNotReadyLeft > 0) {
        /* AMC131M02 业务测量快照尚未形成，固件返回 error=6 detail=2，由Qt延时重试。 */
        --m_amcNotReadyLeft;
        errorCode = 6U;
        detail = 2U;
    }

    bacp::Frame ack;
    ack.command = bacp::ValidateConfigAck;
    ack.flags = quint8(bacp::IsAck
                       | (errorCode != 0U ? quint8(bacp::IsError) : quint8(0U)));
    ack.sequence = frame.sequence;
    ack.param[0] = frame.param[0];
    ack.payload = bacp::PayloadWriter()
                      .u32(taskId)
                      .u32(configCrc)
                      .u8(errorCode != 0U ? 1U : 0U)
                      .u8(errorCode != 0U ? kStateFault : 2U)
                      .u16(errorCode)
                      .u32(detail)
                      .toByteArray();
    sendFrame(ack);
    logLine(QStringLiteral("RX VALIDATE_CONFIG task=%1 seq=%2 crc=%3 -> TX VALIDATE_CONFIG_ACK %4")
                .arg(taskId)
                .arg(int(frame.sequence))
                .arg(hex32(configCrc))
                .arg(errorCode == 0U ? QStringLiteral("accepted")
                                     : QStringLiteral("rejected error=%1 detail=%2")
                                           .arg(int(errorCode)).arg(detail)));
}

void SimBoard::handleStart(const bacp::Frame &frame)
{
    const bacp::PayloadReader p(frame.payload);
    const quint32 taskId = p.u32(0);
    const quint32 configCrc = p.u32(4);
    const quint8 mode = frame.param[0];

    quint8 result = kSubmitAccepted;
    QString reason = QStringLiteral("accepted");
    if (p.size() != 8 || taskId == 0U || mode < 1U || mode > 3U) {
        result = 2U;
        reason = QStringLiteral("invalid argument");
    } else if (m_activeTaskId != 0U) {
        result = taskId == m_activeTaskId ? kSubmitDuplicate : 4U;
        reason = result == kSubmitDuplicate ? QStringLiteral("duplicate")
                                            : QStringLiteral("busy");
    } else if (!m_config.valid || !m_plan.valid) {
        result = 3U;
        reason = QStringLiteral("not ready");
    } else if (configCrc != m_config.crc32 || taskId != m_config.taskId
               || mode != m_config.mode || taskId != m_plan.taskId
               || mode != m_plan.mode) {
        result = 5U;
        reason = QStringLiteral("config mismatch");
    }

    bacp::Frame ack;
    ack.command = bacp::StartTestAck;
    ack.flags = quint8(bacp::IsAck
                       | (result > kSubmitDuplicate ? quint8(bacp::IsError) : quint8(0U)));
    ack.sequence = frame.sequence;
    ack.param[0] = mode;
    ack.param[1] = result;
    ack.payload = frame.payload;
    sendFrame(ack);
    logLine(QStringLiteral("RX START_TEST task=%1 mode=%2 seq=%3 -> TX START_TEST_ACK result=%4 (%5)")
                .arg(taskId).arg(int(mode)).arg(int(frame.sequence))
                .arg(int(result)).arg(reason));

    if (result <= kSubmitDuplicate && m_activeTaskId == 0U)
        beginExecution();
}

void SimBoard::handleStop(const bacp::Frame &frame)
{
    const bacp::PayloadReader p(frame.payload);
    const quint32 taskId = p.u32(0);
    const quint8 reason = p.u8(4);
    const bool relevant = m_activeTaskId != 0U && taskId == m_activeTaskId;

    bacp::Frame ack = frame;
    ack.command = bacp::StopTestAck;
    ack.flags = quint8(bacp::IsAck | (relevant ? quint8(0U) : quint8(bacp::IsError)));
    sendFrame(ack);
    logLine(QStringLiteral("RX STOP_TEST task=%1 reason=%2 -> TX STOP_TEST_ACK %3")
                .arg(taskId).arg(int(reason))
                .arg(relevant ? QStringLiteral("accepted") : QStringLiteral("no such task")));

    if (relevant)
        abortTask(reason);
}

void SimBoard::handleStatusQuery(const bacp::Frame &frame)
{
    const bacp::PayloadReader p(frame.payload);
    const quint32 requested = p.u32(0);
    TaskSnapshot snapshot = m_snapshot;
    /* 固件：查询时没有运行任务返回明确空闲快照，不遗留上一个任务号。 */
    if (m_activeTaskId == 0U)
        snapshot = TaskSnapshot{};

    logLine(QStringLiteral("RX GET_TEST_STATUS requested=%1 -> TX STATE_CHANGED snapshot")
                .arg(requested));
    if (requested != 0U && snapshot.taskId != 0U && requested != snapshot.taskId)
        return;
    sendStateFrame(snapshot);
}

void SimBoard::handlePowerApplied(const bacp::Frame &frame)
{
    const bacp::PayloadReader p(frame.payload);
    logLine(QStringLiteral("RX POWER_APPLIED task=%1 request=%2 target=%3mV actual=%4mV applied=%5")
                .arg(p.u32(0)).arg(p.u32(4)).arg(p.i32(8)).arg(p.i32(12)).arg(int(p.u8(16))));
    if (m_phase != Phase::AwaitingPower)
        return;
    if (p.u32(0) != m_activeTaskId || p.u32(4) != m_powerRequestId
        || p.i32(8) != m_power.targetVoltageMv) {
        return;
    }

    m_timeout.stop();
    m_phase = Phase::Running;
    if (p.u8(16) == 0U) {
        m_pendingFault = kFaultPowerFailed;
        finalize();
        return;
    }
    continuePlan();
}

void SimBoard::handleSequenceEnd(const bacp::Frame &frame)
{
    const bacp::PayloadReader p(frame.payload);
    logLine(QStringLiteral("RX STEP_SEQUENCE_END task=%1 flags=%2 lastActual=%3mV")
                .arg(p.u32(0)).arg(int(p.u8(4))).arg(p.i32(8)));
    if (m_phase != Phase::AwaitingSequenceEnd || p.u32(0) != m_activeTaskId)
        return;

    m_timeout.stop();
    m_phase = Phase::Running;
    publishVoltages();
    m_completedCycles = 1U;
    m_modeExecuted = true;
    continuePlan();
}

void SimBoard::beginExecution()
{
    m_activeTaskId = m_config.taskId;
    m_mode = m_config.mode;
    m_stopRequested = false;
    m_stopReason = 0U;
    m_pendingFault = 0U;
    m_planIndex = 0;
    m_modeExecuted = false;
    m_completedCycles = 0U;
    m_cycle = 0;
    m_cycleTotal = 0;
    m_phase = Phase::Running;
    logLine(QStringLiteral("task %1 started: mode=%2 planSteps=%3")
                .arg(m_activeTaskId).arg(modeName(m_mode)).arg(int(m_plan.steps.size())));

    publishState(kStateLoadConfig, 1U, 0U, 0U);
    publishState(kStateSafetyCheck, 3U, 0U, 100U);
    schedule(m_options.stepDelayMs, [this] { runPlanStep(); });
}

void SimBoard::runPlanStep()
{
    if (m_stopRequested) {
        finalize();
        return;
    }
    if (m_planIndex >= m_plan.steps.size()) {
        if (!m_modeExecuted)
            m_pendingFault = kFaultPlan;
        finalize();
        return;
    }

    const PlanStep &step = m_plan.steps.at(m_planIndex);
    publishState(kStateRunTest, step.order, m_completedCycles, stepProgress(m_planIndex));
    switch (step.action) {
    case bacp::ActionSetPower:
        /* 初始电压由Qt在启动前预置；仅当显式开启握手时才模拟运行期电源请求。 */
        if (m_options.powerHandshake) {
            requestPower(step.argument0);
            return;
        }
        break;
    case bacp::ActionLoopStepVoltage:
        enterSweep();
        return;
    case bacp::ActionMeasurePickup:
        beginCycles(1);
        return;
    case bacp::ActionMeasureMetrics:
        beginCycles(agingCycleCount());
        return;
    case bacp::ActionSafeFinish:
        finalize();
        return;
    default:
        break;
    }
    schedule(m_options.stepDelayMs, [this] { continuePlan(); });
}

void SimBoard::beginCycles(quint16 cycleCount)
{
    m_cycleTotal = int(cycleCount);
    m_cycle = 0;
    m_cycleStepIndex = m_planIndex;
    m_cycleStepOrder = m_plan.steps.at(m_planIndex).order;
    runNextCycle();
}

void SimBoard::runNextCycle()
{
    if (m_stopRequested) {
        finalize();
        return;
    }
    if (m_cycle >= m_cycleTotal) {
        m_modeExecuted = true;
        continuePlan();
        return;
    }
    ++m_cycle;
    m_completedCycles = quint16(m_cycle);
    m_cyclePhase = 0;
    runCyclePhase();
}

void SimBoard::runCyclePhase()
{
    /* 进入下一测量阶段前，先把上一阶段排队的指标成批发出。 */
    flushMetrics();
    const quint16 cycle = quint16(m_cycle);
    switch (m_cyclePhase) {
    case 0: publishContactSet(cycle, false); break;
    case 1: publishCoil(cycle); break;
    case 2: publishTiming(cycle, true); break;
    case 3: publishContactSet(cycle, true); break;
    default:
        publishTiming(cycle, false);
        ++m_cyclePhase;
        schedule(m_options.phaseDelayMs, [this] {
            publishState(kStateRunTest, m_cycleStepOrder, m_completedCycles,
                         stepProgress(m_cycleStepIndex));
            schedule(m_cycle < m_cycleTotal ? agingCycleDelayMs() : 0, [this] { runNextCycle(); });
        });
        return;
    }
    ++m_cyclePhase;
    schedule(m_options.phaseDelayMs, [this] { runCyclePhase(); });
}

void SimBoard::continuePlan()
{
    ++m_planIndex;
    schedule(m_options.stepDelayMs, [this] { runPlanStep(); });
}

void SimBoard::enterSweep()
{
    /* 步进电压由Qt主控逐点扫描，板卡只等待序列结束通知后发布吸合/保持/释放电压。 */
    m_phase = Phase::AwaitingSequenceEnd;
    logLine(QStringLiteral("sweep: voltage is driven by Qt, waiting for STEP_SEQUENCE_END "
                           "(timeout %1 ms)").arg(m_options.sweepTimeoutMs));
    m_timeout.start(qMax(1, m_options.sweepTimeoutMs));
}

void SimBoard::requestPower(qint32 targetVoltageMv)
{
    const quint32 timeoutMs = qMin<quint32>(m_config.actionTimeoutMs, 120000U);
    m_phase = Phase::AwaitingPower;
    m_power.requestId = ++m_powerRequestId;
    m_power.targetVoltageMv = targetVoltageMv;

    bacp::Frame frame;
    frame.command = bacp::PowerRequest;
    frame.sequence = nextEventSequence();
    frame.payload = bacp::PayloadWriter()
                        .u32(m_activeTaskId)
                        .u32(m_power.requestId)
                        .i32(targetVoltageMv)
                        .u32(timeoutMs)
                        .toByteArray();
    sendFrame(frame);
    logLine(QStringLiteral("TX POWER_REQUEST task=%1 request=%2 target=%3mV timeout=%4ms")
                .arg(m_activeTaskId).arg(m_power.requestId)
                .arg(targetVoltageMv).arg(timeoutMs));
    m_timeout.start(qMax(1, int(timeoutMs)));
}

void SimBoard::finalize()
{
    cancelScheduled();
    m_timeout.stop();
    m_phase = Phase::Finalizing;
    publishState(kStateFinalize, 8U, m_completedCycles, 800U);
    schedule(m_options.stepDelayMs, [this] { completeTask(); });
}

void SimBoard::completeTask()
{
    quint16 fault = m_pendingFault;
    quint8 result = kResultPass;
    if (m_stopRequested) {
        result = kResultAborted;
        fault = stopFaultCode(m_stopReason);
    } else if (fault != 0U) {
        result = kResultFault;
    }

    const quint32 taskId = m_activeTaskId;
    if (result == kResultPass) {
        publishState(kStateCompleted, 9U, m_completedCycles, 1000U);
        publishFinished(kResultPass, kStateCompleted, 0U);
    } else {
        publishState(kStateFault, 9U, m_completedCycles, 1000U);
        publishFault(fault);
        publishFinished(result, kStateFault, fault);
    }

    m_activeTaskId = 0U;
    m_phase = Phase::Idle;
    logLine(QStringLiteral("task %1 finished: result=%2 cycles=%3 fault=%4")
                .arg(taskId).arg(resultName(result))
                .arg(int(m_completedCycles)).arg(hex16(fault)));
    emit taskStateChanged();
    emit taskFinished(taskId, result, m_completedCycles);
}

void SimBoard::abortTask(quint8 stopReason)
{
    if (m_activeTaskId == 0U)
        return;
    m_stopRequested = true;
    m_stopReason = stopReason;
    cancelScheduled();
    m_timeout.stop();
    m_phase = Phase::Running;
    finalize();
}

void SimBoard::onTimeout()
{
    if (m_phase != Phase::AwaitingPower && m_phase != Phase::AwaitingSequenceEnd)
        return;
    logLine(QStringLiteral("timeout while %1").arg(phaseName(m_phase)));
    m_pendingFault = kFaultPowerTimeout;
    cancelScheduled();
    m_timeout.stop();
    m_phase = Phase::Running;
    finalize();
}

void SimBoard::schedule(int delayMs, std::function<void()> step)
{
    m_next = std::move(step);
    m_step.start(qMax(0, delayMs));
}

void SimBoard::cancelScheduled()
{
    m_step.stop();
    m_next = {};
}

void SimBoard::runScheduled()
{
    if (!m_next)
        return;
    const std::function<void()> next = std::move(m_next);
    m_next = {};
    next();
}

quint16 SimBoard::stepProgress(int stepIndex) const
{
    const int count = int(m_plan.steps.size());
    if (count <= 0)
        return 0U;
    return quint16(200 + 700 * (stepIndex + 1) / count);
}

quint16 SimBoard::agingCycleCount() const
{
    return m_options.cycleCountOverride > 0 ? m_options.cycleCountOverride
                                            : m_plan.cycleCount;
}

int SimBoard::agingCycleDelayMs() const
{
    int delay = int(m_config.cycleDelayMs);
    if (m_options.cycleDelayCapMs >= 0)
        delay = qMin(delay, m_options.cycleDelayCapMs);
    return delay;
}

void SimBoard::transmit(const QByteArray &bytes)
{
    if (m_fragmented) {
        for (qsizetype offset = 0; offset < bytes.size(); offset += kFragmentSize)
            m_chunks.enqueue(bytes.mid(offset, kFragmentSize));
        if (!m_fragmentPump.isActive())
            m_fragmentPump.start(kFragmentGapMs);
        return;
    }
    if (m_chunks.isEmpty()) {
        writeBytes(bytes);
        return;
    }
    /* 仍有未发完的分片时保持先后顺序，整段排在其后。 */
    m_chunks.enqueue(bytes);
    if (!m_fragmentPump.isActive())
        m_fragmentPump.start(kFragmentGapMs);
}

void SimBoard::sendFrame(const bacp::Frame &frame)
{
    /* 状态、故障和完成帧必须晚于此前排队的指标帧（固件Note 30）。 */
    if (frame.command != bacp::MetricResult)
        flushMetrics();
    emit frameSent(frame);
    if (frame.command == bacp::MetricResult)
        ++m_metricsSent;
    transmit(bacp::pack(frame));
}

void SimBoard::writeBytes(const QByteArray &bytes)
{
    if (m_linkUp && !bytes.isEmpty())
        m_socket->write(bytes);
}

void SimBoard::sendHeartbeat()
{
    if (m_heartbeatMuted || !m_linkUp)
        return;
    bacp::Frame frame;
    frame.command = bacp::Heartbeat;
    frame.flags = bacp::AckRequired;
    frame.sequence = ++m_hbSequence;
    frame.param[0] = quint8(m_options.boardId);
    emit heartbeatTraced(QStringLiteral("TX HEARTBEAT seq=%1 board=%2")
                             .arg(int(frame.sequence)).arg(m_options.boardId));
    sendFrame(frame);
}

void SimBoard::pumpFragments()
{
    if (m_chunks.isEmpty())
        return;
    writeBytes(m_chunks.dequeue());
    if (!m_chunks.isEmpty())
        m_fragmentPump.start(kFragmentGapMs);
}

void SimBoard::flushMetrics()
{
    m_metricPacer.stop();
    if (m_metricQueue.isEmpty())
        return;
    const int count = int(m_metricQueue.size());
    QByteArray burst;
    while (!m_metricQueue.isEmpty()) {
        const bacp::Frame frame = m_metricQueue.dequeue();
        emit frameSent(frame);
        ++m_metricsSent;
        burst += bacp::pack(frame);
    }
    logLine(QStringLiteral("TX METRIC_RESULT x%1 task=%2")
                .arg(count).arg(m_activeTaskId));
    transmit(burst);
}

void SimBoard::pumpMetrics()
{
    if (m_metricQueue.isEmpty())
        return;
    sendFrame(m_metricQueue.dequeue());
    if (!m_metricQueue.isEmpty())
        m_metricPacer.start(qMax(1, m_options.metricGapMs));
}

void SimBoard::publishState(quint8 state, quint8 stepOrder, quint16 cycle, quint16 progress)
{
    m_snapshot.taskId = m_activeTaskId;
    m_snapshot.mode = m_mode;
    m_snapshot.state = state;
    m_snapshot.stepOrder = stepOrder;
    m_snapshot.cycle = cycle;
    m_snapshot.progress = progress;
    logLine(QStringLiteral("TX STATE_CHANGED task=%1 state=%2 step=%3 cycle=%4 progress=%5")
                .arg(m_activeTaskId).arg(int(state)).arg(int(stepOrder))
                .arg(int(cycle)).arg(int(progress)));
    sendStateFrame(m_snapshot);
    emit taskStateChanged();
}

void SimBoard::sendStateFrame(const TaskSnapshot &snapshot)
{
    bacp::Frame frame;
    frame.command = bacp::StateChanged;
    frame.sequence = nextEventSequence();
    frame.param[0] = snapshot.mode;
    frame.payload = bacp::PayloadWriter()
                        .u32(snapshot.taskId)
                        .u8(snapshot.state)
                        .u8(snapshot.stepOrder)
                        .u16(snapshot.cycle)
                        .u16(snapshot.progress)
                        .u8(0U)
                        .u8(0U)
                        .u32(nowMicros())
                        .toByteArray();
    sendFrame(frame);
}

void SimBoard::queueMetric(quint16 cycle, quint8 itemBit, quint8 channel,
                           const sim::MetricSample &sample)
{
    bacp::Frame frame;
    frame.command = bacp::MetricResult;
    frame.sequence = nextEventSequence();
    frame.param[0] = m_mode;
    frame.payload = bacp::PayloadWriter()
                        .u32(m_activeTaskId)
                        .u16(cycle)
                        .u8(0U) /* 固件尚未携带XML步骤号。 */
                        .u8(itemBit)
                        .u8(channel)
                        .u8(sample.unit)
                        .u8(sample.valid ? 1U : 0U)
                        .u8(0U) /* result=0：合格判定由Qt按数据库规则完成。 */
                        .i32(sample.value)
                        .u32(nowMicros())
                        .u32(sample.faultFlags)
                        .toByteArray();
    emit metricTraced(QStringLiteral("TX METRIC task=%1 cycle=%2 bit=%3 ch=%4 value=%5 %6 "
                                     "valid=%7 fault=%8")
                          .arg(m_activeTaskId).arg(int(cycle)).arg(int(itemBit))
                          .arg(channelName(itemBit, channel)).arg(sample.value)
                          .arg(bacp::unitName(sample.unit)).arg(int(sample.valid ? 1 : 0))
                          .arg(sample.faultFlags));
    m_metricQueue.enqueue(frame);
    /* 间隔为0时等到下一帧非指标报文或下一测量阶段再成批发出。 */
    if (m_options.metricGapMs > 0 && !m_metricPacer.isActive())
        m_metricPacer.start(qMax(1, m_options.metricGapMs));
}

void SimBoard::publishContactSet(quint16 cycle, bool normallyOpen)
{
    /* 与固件一致：NMOS断开时测NC触点，吸合后测NO触点；通道号=组号*2+(NC?1:0)。 */
    for (int group = 0; group < 4; ++group) {
        const quint8 channel = quint8(group * 2 + (normallyOpen ? 0 : 1));
        queueMetric(cycle, 5U, channel, m_metrics.sample(5, group));
    }
}

void SimBoard::publishCoil(quint16 cycle)
{
    queueMetric(cycle, 0U, bacp::kChannelGlobal, m_metrics.sample(0));
    queueMetric(cycle, 1U, bacp::kChannelGlobal, m_metrics.sample(1));
}

void SimBoard::publishTiming(quint16 cycle, bool pickup)
{
    const quint8 breakBit = pickup ? 9U : 10U;
    const quint8 actionBit = pickup ? 6U : 7U;
    const quint8 bounceBit = pickup ? 8U : 11U;

    qint32 breakMax = 0;
    qint32 actionMax = 0;
    qint32 bounceMax = 0;
    bool breakAllValid = true;
    bool actionAllValid = true;
    bool bounceAllValid = true;
    quint32 aggregateFaults = 0U;
    for (int group = 0; group < 4; ++group) {
        const sim::MetricSample breakSample = m_metrics.sample(breakBit, group);
        const sim::MetricSample actionSample = m_metrics.sample(actionBit, group);
        const sim::MetricSample bounceSample = m_metrics.sample(bounceBit, group);
        queueMetric(cycle, breakBit, quint8(group), breakSample);
        queueMetric(cycle, actionBit, quint8(group), actionSample);
        queueMetric(cycle, bounceBit, quint8(group), bounceSample);

        breakAllValid = breakAllValid && breakSample.valid;
        actionAllValid = actionAllValid && actionSample.valid;
        bounceAllValid = bounceAllValid && bounceSample.valid;
        /* 汇总值取各组有效值的最大值，无效结果不参与。 */
        if (breakSample.valid)
            breakMax = qMax(breakMax, breakSample.value);
        if (actionSample.valid)
            actionMax = qMax(actionMax, actionSample.value);
        if (bounceSample.valid)
            bounceMax = qMax(bounceMax, bounceSample.value);
        aggregateFaults |= breakSample.faultFlags | actionSample.faultFlags
                           | bounceSample.faultFlags;
    }

    /* 汇总通道0xFF：四组对应指标全部有效时才有效。 */
    sim::MetricSample allBreak;
    allBreak.unit = bacp::UnitMicrosecond;
    allBreak.value = breakMax;
    allBreak.valid = breakAllValid;
    allBreak.faultFlags = aggregateFaults;
    sim::MetricSample allAction = allBreak;
    allAction.value = actionMax;
    allAction.valid = actionAllValid;
    sim::MetricSample allBounce = allBreak;
    allBounce.value = bounceMax;
    allBounce.valid = bounceAllValid;
    queueMetric(cycle, breakBit, bacp::kChannelGlobal, allBreak);
    queueMetric(cycle, actionBit, bacp::kChannelGlobal, allAction);
    queueMetric(cycle, bounceBit, bacp::kChannelGlobal, allBounce);
}

void SimBoard::publishVoltages()
{
    const sim::MetricSample pickup = m_metrics.sample(2);
    const sim::MetricSample release = m_metrics.sample(4);
    queueMetric(1U, 2U, bacp::kChannelGlobal, pickup);
    queueMetric(1U, 4U, bacp::kChannelGlobal, release);

    /* 保持电压=[释放,吸合]区间拆两帧：0xFE低值、0xFD高值，两端都有效才有效。 */
    sim::MetricSample low = release;
    sim::MetricSample high = pickup;
    const bool rangeValid = pickup.valid && release.valid
                            && !m_metrics.invalidBits().contains(3);
    low.valid = rangeValid;
    high.valid = rangeValid;
    if (!rangeValid) {
        low.value = 0;
        high.value = 0;
        low.faultFlags = 0x00000001U;
        high.faultFlags = 0x00000001U;
    } else if (m_metrics.failBits().contains(3)) {
        low.value = sim::MetricSource::profile(3).outOfLimit;
    }
    queueMetric(1U, 3U, bacp::kChannelRangeLow, low);
    queueMetric(1U, 3U, bacp::kChannelRangeHigh, high);
}

void SimBoard::publishFault(quint16 faultCode)
{
    bacp::Frame frame;
    frame.command = bacp::FaultEvent;
    frame.sequence = nextEventSequence();
    frame.payload = bacp::PayloadWriter()
                        .u32(m_activeTaskId)
                        .u16(faultCode)
                        .u8(m_snapshot.state)
                        .u8(m_snapshot.stepOrder)
                        .u32(faultCode)
                        .u16(m_completedCycles)
                        .u8(kSeverityAbort)
                        .u8(0U)
                        .toByteArray();
    logLine(QStringLiteral("TX FAULT_EVENT task=%1 code=%2 cycle=%3")
                .arg(m_activeTaskId).arg(hex16(faultCode)).arg(int(m_completedCycles)));
    sendFrame(frame);
}

void SimBoard::publishFinished(quint8 result, quint8 finalState, quint16 faultCode)
{
    bacp::Frame frame;
    frame.command = bacp::TestFinished;
    frame.sequence = nextEventSequence();
    frame.payload = bacp::PayloadWriter()
                        .u32(m_activeTaskId)
                        .u8(result)
                        .u8(finalState)
                        .u16(m_completedCycles)
                        .u16(0U)
                        .u16(0U)
                        .u16(faultCode)
                        .u16(0U)
                        .toByteArray();
    logLine(QStringLiteral("TX TEST_FINISHED task=%1 result=%2 finalState=%3 cycles=%4 fault=%5")
                .arg(m_activeTaskId).arg(resultName(result)).arg(int(finalState))
                .arg(int(m_completedCycles)).arg(hex16(faultCode)));
    sendFrame(frame);
}
