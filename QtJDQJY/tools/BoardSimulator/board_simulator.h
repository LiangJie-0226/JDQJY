/**
 * @file board_simulator.h
 * @brief 单块下位机板卡的模拟：TCP链路、心跳认槽、命令应答和试验状态机。
 *
 * 可观察行为对照固件 EsJDQJY/app 的 app_net.c 与 app_relay_test.c：
 *   - 心跳 HEARTBEAT(0x10) 的 param[0] 携带 1 基板卡ID，上位机据此识别槽位；
 *   - SET_TEST_CONFIG / SET_TEST_PLAN 只保存快照，不回应答；
 *   - VALIDATE_CONFIG、START_TEST、STOP_TEST 回 |0x80 应答并沿用请求序号；
 *   - GET_TEST_STATUS 返回当前状态快照；无任务时为 (taskId=0, state=0)；
 *   - 任务按冻结计划逐步上报 STATE_CHANGED：启动 1→3，逐步 6，收尾 8，
 *     正常结束 9，故障或停止 10；TEST_FINISHED 永远晚于全部 METRIC_RESULT。
 *
 * 固件用阻塞等待实现流程，这里改为定时器驱动的单线程状态机，
 * 以便在任务执行期间仍然响应 STOP_TEST、断线和故障注入。
 */
#ifndef BOARD_SIMULATOR_H
#define BOARD_SIMULATOR_H

#include "bacp_frame.h"
#include "metric_source.h"

#include <QAbstractSocket>
#include <QElapsedTimer>
#include <QObject>
#include <QQueue>
#include <QSet>
#include <QTimer>
#include <functional>

class QTcpSocket;

/** @brief 一块模拟板卡的可配置参数。 */
struct SimBoardOptions {
    int boardId = 1;                              ///< 1基板卡ID（心跳param[0]），对应上位机槽位 boardId-1。
    QString host = QStringLiteral("127.0.0.1");   ///< 上位机TCP服务端地址。
    quint16 port = 6000U;                        ///< 上位机TCP服务端端口。
    int heartbeatMs = 2000;                      ///< 心跳周期，与固件 APP_NET_HEARTBEAT_INTERVAL_MS 一致。
    int reconnectMs = 2000;                      ///< 断线重连周期；0表示不自动重连。
    int connectDelayMs = 0;                      ///< 首次连接前的延迟，用于错开多块板卡的接入时机。
    int stepDelayMs = 40;                        ///< 计划步骤之间的间隔。
    int phaseDelayMs = 0;                        ///< 单轮内各测量阶段（触点/线圈/吸合/释放）之间的间隔。
    int metricGapMs = 0;                         ///< 相邻指标帧的间隔；0表示同批指标一次发出。
    int cycleDelayCapMs = -1;                    ///< 老化轮次间隔上限；-1表示按下发的 cycleDelayMs。
    quint16 cycleCountOverride = 0U;             ///< 老化轮次覆盖；0表示按计划轮次。
    int sweepTimeoutMs = 120000;                 ///< 步进模式等待 STEP_SEQUENCE_END 的超时。
    int amcNotReadyTimes = 0;                    ///< 前N次综合校验返回“AMC快照未就绪”。
    quint16 validateErrorCode = 0U;              ///< 非0时综合校验固定以该错误码失败。
    bool continueOnHostDisconnect = false;          ///< 仅测试具备断线继续能力的板卡；默认仍按固件模型断线中止。
    bool powerHandshake = false;                 ///< 执行到 SET_POWER 时先发 POWER_REQUEST（当前固件未启用）。
    quint32 randomSeed = 0U;                     ///< 指标数据种子；0表示由板卡ID推导。
};

/**
 * @class SimBoard
 * @brief 模拟一块嵌入式板卡。
 *
 * 所有接口和信号都在对象所属线程内使用；QTcpSocket 的异步事件驱动拆帧和状态机推进。
 */
class SimBoard : public QObject
{
    Q_OBJECT
public:
    /** @brief 试验任务当前所处阶段。 */
    enum class Phase { Idle, Running, AwaitingPower, AwaitingSequenceEnd, Finalizing };

    /** @brief 按参数创建尚未连接的模拟板卡。 */
    explicit SimBoard(const SimBoardOptions &options, QObject *parent = nullptr);
    ~SimBoard() override;

    int boardId() const { return m_options.boardId; }
    int slot() const { return m_options.boardId - 1; }
    const SimBoardOptions &options() const { return m_options; }
    bool isConnected() const { return m_linkUp; }
    Phase phase() const { return m_phase; }
    quint16 completedCycles() const { return m_completedCycles; }
    quint32 activeTaskId() const { return m_activeTaskId; }
    int validateRequestCount() const { return m_validateRequests; }
    quint32 metricsSent() const { return m_metricsSent; }
    bool isFragmented() const { return m_fragmented; }
    bool isHeartbeatMuted() const { return m_heartbeatMuted; }
    const QSet<int> &failBits() const { return m_metrics.failBits(); }
    const QSet<int> &invalidBits() const { return m_metrics.invalidBits(); }

    /** @brief 连接上位机并启用自动重连。 */
    void open();
    /** @brief 断开并停止自动重连。 */
    void close();
    /** @brief 仅断开当前连接；自动重连设置保持不变。 */
    void dropLink();

    /** @brief 设置超限指标位和无效指标位，对后续指标立即生效。 */
    void setMetricOutcome(const QSet<int> &failBits, const QSet<int> &invalidBits);
    /** @brief 切换是否把发出的帧拆成小片逐段发送，用于验证上位机拆包。 */
    void setFragmented(bool enabled);
    /** @brief 切换是否停发心跳，用于验证上位机心跳超时提示。 */
    void setHeartbeatMuted(bool muted);
    /** @brief 以指定停止原因中止当前任务，效果等同于收到 STOP_TEST。 */
    void requestStop(quint8 reason);
    /** @brief 向运行中的任务注入故障码并立即中止。 */
    void injectFault(quint16 faultCode);
    /** @brief 直接写入任意字节，用于验证上位机重同步。 */
    void sendRaw(const QByteArray &bytes);

    /** @brief 返回一行可读的链路与任务状态。 */
    QString statusText() const;

signals:
    /** @brief 输出一行通信或流程日志。 */
    void logMessage(const QString &text);
    /** @brief 输出一行心跳日志，供界面按需过滤。 */
    void heartbeatTraced(const QString &text);
    /** @brief 输出一行逐项指标日志，供界面按需过滤。 */
    void metricTraced(const QString &text);
    void linkChanged();
    void taskStateChanged();
    /** @brief 任务已走到终点；result 为 1完成、3停止、4故障。 */
    void taskFinished(quint32 taskId, quint8 result, quint16 completedCycles);
    /** @brief 收到上位机发来的一帧完整报文。 */
    void frameReceived(const bacp::Frame &frame);
    /** @brief 已向上位机写出一帧报文。 */
    void frameSent(const bacp::Frame &frame);

private slots:
    void onConnected();
    void onDisconnected();
    void onReadyRead();
    void onSocketError(QAbstractSocket::SocketError error);

private:
    /** @brief SET_TEST_CONFIG 下发的不可变配置快照。 */
    struct TestConfig {
        bool valid = false;
        quint32 taskId = 0U;
        quint8 mode = 0U;
        quint8 contactGroups = 0U;
        quint32 templateId = 0U;
        quint32 testCaseId = 0U;
        quint16 enabledMetricMask = 0U;
        quint16 requiredMetricMask = 0U;
        qint32 startVoltageMv = 0;
        qint32 maxVoltageMv = 0;
        qint32 stepVoltageMv = 0;
        qint32 ratedVoltageMv = 0;
        quint32 stableTimeMs = 0U;
        quint32 cycleDelayMs = 500U;
        quint32 actionTimeoutMs = 10000U;
        quint16 cycleCount = 1U;
        quint32 crc32 = 0U;
    };

    /** @brief SET_TEST_PLAN 下发的一条定长步骤。 */
    struct PlanStep {
        quint8 order = 0U;
        quint8 action = 0U;
        quint8 owner = 0U;
        quint8 flags = 0U;
        quint8 state = 0U;
        qint32 argument0 = 0;
        qint32 argument1 = 0;
    };

    /** @brief SET_TEST_PLAN 下发的冻结执行计划。 */
    struct TestPlan {
        bool valid = false;
        quint32 taskId = 0U;
        quint8 mode = 0U;
        quint8 cycleFirst = 0U;
        quint8 cycleLast = 0U;
        quint16 cycleCount = 1U;
        quint32 crc32 = 0U;
        QList<PlanStep> steps;
    };

    /** @brief GET_TEST_STATUS 返回的状态快照，与固件 s_status 对应。 */
    struct TaskSnapshot {
        quint32 taskId = 0U;
        quint8 mode = 0U;
        quint8 state = 0U;
        quint8 stepOrder = 0U;
        quint16 cycle = 0U;
        quint16 progress = 0U;
    };

    /** @brief 运行期等待 Qt 回送的电源请求。 */
    struct PendingPower {
        quint32 requestId = 0U;
        qint32 targetVoltageMv = 0;
    };

    void connectNow();
    void linkLost();
    void handleFrame(const bacp::Frame &frame);
    void applyTestConfig(const bacp::Frame &frame);
    void applyTestPlan(const bacp::Frame &frame);
    void handleValidate(const bacp::Frame &frame);
    void handleStart(const bacp::Frame &frame);
    void handleStop(const bacp::Frame &frame);
    void handleStatusQuery(const bacp::Frame &frame);
    void handlePowerApplied(const bacp::Frame &frame);
    void handleSequenceEnd(const bacp::Frame &frame);

    void beginExecution();
    void runPlanStep();
    void beginCycles(quint16 cycleCount);
    void runNextCycle();
    void runCyclePhase();
    void continuePlan();
    void enterSweep();
    void requestPower(qint32 targetVoltageMv);
    void finalize();
    void completeTask();
    void abortTask(quint8 stopReason);
    void onTimeout();

    void schedule(int delayMs, std::function<void()> step);
    void cancelScheduled();
    void runScheduled();
    quint16 stepProgress(int stepIndex) const;
    quint16 agingCycleCount() const;
    int agingCycleDelayMs() const;

    void sendFrame(const bacp::Frame &frame);
    void transmit(const QByteArray &bytes);
    void writeBytes(const QByteArray &bytes);
    void sendHeartbeat();
    void pumpFragments();
    void flushMetrics();
    void pumpMetrics();
    void publishState(quint8 state, quint8 stepOrder, quint16 cycle, quint16 progress);
    void sendStateFrame(const TaskSnapshot &snapshot);
    void queueMetric(quint16 cycle, quint8 itemBit, quint8 channel, const sim::MetricSample &sample);
    void publishContactSet(quint16 cycle, bool normallyOpen);
    void publishCoil(quint16 cycle);
    void publishTiming(quint16 cycle, bool pickup);
    void publishVoltages();
    void publishFault(quint16 faultCode);
    void publishFinished(quint8 result, quint8 finalState, quint16 faultCode);

    quint8 nextEventSequence() { return ++m_eventSequence; }
    quint32 nowMicros() const { return quint32(m_elapsed.elapsed()) * 1000U; }
    void logLine(const QString &text) { emit logMessage(text); }

    SimBoardOptions m_options;
    sim::MetricSource m_metrics;
    QTcpSocket *m_socket = nullptr;
    bacp::FrameAssembler m_assembler;

    QTimer m_heartbeat;
    QTimer m_reconnect;
    QTimer m_step;
    QTimer m_metricPacer;
    QTimer m_fragmentPump;
    QTimer m_timeout;
    std::function<void()> m_next;
    QQueue<QByteArray> m_chunks;
    QQueue<bacp::Frame> m_metricQueue;
    QElapsedTimer m_elapsed;

    bool m_wanted = false;            ///< 是否应保持连接。
    bool m_autoReconnect = false;     ///< 断线后是否自动重连。
    bool m_linkUp = false;            ///< TCP是否已连接。
    bool m_connectDelayed = false;    ///< 首次连接延迟是否已安排。
    bool m_fragmented = false;        ///< 是否逐小片发送。
    bool m_heartbeatMuted = false;    ///< 是否停发心跳。
    quint8 m_hbSequence = 0U;         ///< 心跳序号。
    quint8 m_eventSequence = 0U;      ///< 事件帧序号。
    quint32 m_loggedCrcErrors = 0U;   ///< 已写入日志的CRC错误数。
    int m_validateRequests = 0;       ///< 收到的综合校验请求次数。
    int m_amcNotReadyLeft = 0;        ///< 仍需返回“AMC快照未就绪”的次数。

    TestConfig m_config;
    TestPlan m_plan;
    TaskSnapshot m_snapshot;
    PendingPower m_power;
    quint32 m_powerRequestId = 0U;

    Phase m_phase = Phase::Idle;
    quint32 m_activeTaskId = 0U;
    quint8 m_mode = 0U;
    int m_planIndex = 0;
    bool m_modeExecuted = false;
    int m_cycleTotal = 0;
    int m_cycle = 0;
    int m_cyclePhase = 0;
    int m_cycleStepIndex = 0;
    quint8 m_cycleStepOrder = 0U;
    quint16 m_completedCycles = 0U;
    bool m_stopRequested = false;
    quint8 m_stopReason = 0U;
    quint16 m_pendingFault = 0U;
    quint32 m_metricsSent = 0U;
};

#endif // BOARD_SIMULATOR_H
