/**
 * @file RelayTestWorkflowService.h
 * @brief 继电器试验启动流程编排服务。
 *
 * 本服务位于界面与底层设备服务之间，统一执行“校验业务快照、准备程控
 * 共享电源、等待公共电压稳定、下发BACP开始命令、等待MCU确认”的
 * 启动状态机。
 * MainWindow和TaskExecuteView只提交高层启动意图，不保存流程中间状态，
 * 也不接触SCPI命令、BACP字节流、应答匹配或超时细节。
 */
#ifndef RELAYTESTWORKFLOWSERVICE_H
#define RELAYTESTWORKFLOWSERVICE_H

#include <QObject>
#include <QHash>
#include <QList>
#include <QSet>

#include "model/RelayTestProfile.h"
#include "protocol/BacpRelayTestCodec.h"

class DeviceConnectionService;
class PowerSupplyService;
class RelayTestCommandService;
class MeasurementWriter;

/**
 * @brief 三种继电器试验共用的启动流程编排器。
 *
 * 全部卡槽共用一台程控电源和兼容的电压流程；各槽独立控制K0/NMOS，
 * 保留独立的sub_task、START_TEST应答和指标记录。
 */
class RelayTestWorkflowService final : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief 构造流程编排服务并建立内部服务信号连接。
     * @param connection TCP设备连接服务，不转移所有权。
     * @param command BACP继电器命令服务，不转移所有权。
     * @param powerSupplies 仅包含一台公共程控电源的列表，不转移所有权。
     * @param parent Qt父对象。
     */
    explicit RelayTestWorkflowService(DeviceConnectionService *connection,
                                      RelayTestCommandService *command,
                                      const QList<PowerSupplyService *> &powerSupplies,
                                      QObject *parent = nullptr);

    /**
     * @brief 启动指定工位的继电器试验准备流程。
     * @param slot 零基工位编号，合法范围由连接服务决定。
     * @param profile 工作台已解析完成的不可变任务配置快照。
     * @return 成功进入电源准备阶段返回true；同步校验失败返回false。
     */
    bool startTest(int slot, const RelayTestProfile &profile);

    /**
     * @brief 启动由一个calib_task和多个卡槽sub_task组成的批次实验。
     * @param slotIndices 零基卡槽集合。
     * @param profiles 与slotIndices逐项对应的不可变配置快照。
     * @return 成功创建批次并进入电源准备阶段返回true。
     */
    bool startBatch(const QList<int> &slotIndices,
                    const QList<RelayTestProfile> &profiles,
                    const QHash<int, QString> &originalReports = {});

    static bool retryProfilesCompatible(const RelayTestProfile &a, const RelayTestProfile &b) { return compatibleProfiles(a,b); }

    /** @brief 重新加载程控电源串口和稳定判定设置。 */
    void reloadPowerSupplySettings();

    /** @brief 停止指定槽；确认板端关断前保留公共输出，停止超时按整组故障处理。 */
    bool stopTest(int slot);

    /** @brief 返回当前是否存在等待程控电源稳定的启动任务。 */
    bool isPreparing() const;

signals:
    void testRestored(int slot, quint32 taskId, const QString &calibTaskId,
                      const QString &subTaskId, const RelayTestProfile &profile);
    /**
     * @brief MCU已经接受任务且数据库任务已创建，工作台可以进入“任务执行中”。
     * @param slot 零基工位编号。
     * @param taskId BACP任务流水号。
     * @param testMode 试验模式：1步进、2额定、3老化。
     * @param calibTaskId 唯一主任务数据库ID。
     * @param subTaskId 唯一子任务数据库ID，指标弹框使用该ID查询记录。
     */
    void testStarted(int slot,
                     quint32 taskId,
                     quint8 testMode,
                     const QString &calibTaskId,
                     const QString &subTaskId);

    /** @brief 启动流程在任一阶段失败，工作台应恢复为可操作状态。 */
    void testStartFailed(int slot, const QString &reason);

    /** @brief 指定卡槽的程控电源产生新的实测电压，单位V。 */
    void measuredVoltageChanged(int slot, double voltageV);

    /** @brief 供主窗口状态栏显示的简短流程状态。 */
    void statusChanged(const QString &message);

    /** @brief 供独立通信日志窗口显示的分类日志。 */
    void logGenerated(const QString &category, const QString &message);

    /** @brief MCU 状态事件，工作台按槽位刷新 8 步流程。 */
    void stateChanged(int slot,
                      quint8 state,
                      quint8 stepOrder,
                      quint16 cycleIndex,
                      quint16 progressPermille);

    /** @brief MCU 最终结论，工作台闭合数据库任务。 */
    void testFinished(int slot,
                      bool passed,
                      int completedCycles,
                      quint16 failMetricMask);

    /** @brief MCU 请求设置程控电源，业务层需要回 POWER_APPLIED。 */
    void powerAppliedRequired(int slot,
                              quint32 taskId,
                              quint32 requestId,
                              qint32 targetVoltageMv,
                              quint32 timeoutMs);

    /** @brief MCU 保护/流程故障事件。 */
    void faultEventOccurred(int slot,
                            quint32 taskId,
                            quint16 faultCode,
                            const QString &message);

    /** @brief 底层服务错误，主窗口可统一写入应用日志。 */
    void errorOccurred(const QString &message);

private:
    friend class SharedPowerWorkflowTest;
    /** @brief 一个卡槽在批次启动期间使用的持久化和协议上下文。 */
    struct PendingStartContext
    {
        int slot = -1;             ///< 零基工位编号。
        quint32 taskId = 0U;       ///< Qt分配的BACP任务号。
        quint8 testMode = 0U;      ///< 1步进、2额定、3老化。
        QString calibTaskId;       ///< 本批次共享的calib_task UUID。
        QString subTaskId;         ///< 本卡槽唯一的sub_task UUID。
        double targetVoltageV = 0.0; ///< 公共程控电源的目标电压，单位V。
        int roundOffset = 0;       ///< 本次下位机轮次换算为原任务轮次的偏移。
        RelayTestProfile profile;  ///< 下发配置快照所需的完整业务配置。
    };

    /** @brief MCU接受后用于Qt判定和数据库关联的任务运行快照。 */
    struct ActiveTaskContext
    {
        int slot = -1;             ///< 零基工位编号。
        int completedRounds = 0;
        QString calibTaskId;       ///< calib_task UUID。
        QString subTaskId;         ///< sub_task UUID。
        int roundOffset = 0;       ///< 本次下位机轮次换算为原任务轮次的偏移。
        RelayTestProfile profile;  ///< 启动时冻结的判定规则。
        quint32 lastPowerRequestId = 0U; ///< 已接收的最大运行期电源请求号。
    };

    /** @brief 运行中等待 Qt 电源到位的请求。 */
    struct PendingPowerRequest
    {
        quint32 taskId = 0U;
        quint32 requestId = 0U;
        qint32 targetVoltageMv = 0;
        quint32 timeoutMs = 0U;
    };

    /**
     * @brief 模式1步进扫描的Qt主控状态机。
     *
     * Qt按案例参数逐点升压（start→max全程），末点保持电压不变，发送
     * STEP_SEQUENCE_END后等待固件发布全部指标（TEST_FINISHED）才断电。
     */
    struct SweepContext
    {
        quint32 taskId = 0U;       ///< 关联的BACP任务号。
        int pointIndex = 0;        ///< 当前升压点在ascentMv中的下标。
        qint32 lastActualMv = 0;   ///< 最近一次到压实测值（mV）。
        quint32 dwellSerial = 0U;  ///< 驻留定时器代号，用于丢弃过期的单发回调。
        quint32 dwellMs = 500U;    ///< 每点驻留时间，取案例stable_time_ms。
        QList<qint32> ascentMv;    ///< 升压目标点表（mV，末点已钳位到max）。
    };

    /** @brief MCU接受模式1任务后启动本槽的步进扫描状态机。 */
    void beginSweep(int slot, quint32 taskId, const RelayCaseRule &caseRule);

    /** @brief 下发当前扫描点的电源目标并等待到压。 */
    void issueSweepPoint(int slot);

    /** @brief 扫描点到压且驻留结束后推进到下一点或序列结束。 */
    void advanceSweepAfterDwell(int slot, quint32 dwellSerial);

    /** @brief 扫描点到压回调；非本状态机管理的到压事件直接忽略。 */
    void handleSweepPointReady(int slot, double targetVoltageV, double measuredVoltageV);

    /** @brief 扫描点电源准备失败回调；发送停止命令并清理状态机。 */
    void handleSweepPointFailed(int slot, const QString &reason);

    /** @brief 以停止命令中止扫描并清理本槽状态机。 */
    void abortSweep(int slot, quint32 taskId, const QString &reason);

    /** @brief 任务结束、断连或重连空闲时清理本槽扫描状态机。 */
    void clearSweepForSlot(int slot);

    /** @brief 指定卡槽电源到压后，仅向该卡槽下发BACP START_TEST命令。 */
    void ensureMeasurementWriter();
    void finishAbortedTask(const ActiveTaskContext &context);
    void sendPendingStartCommand(int slot);

    /** @brief 中止指定卡槽的电源准备并刷新共享主任务汇总。 */
    void failPendingPowerItem(int slot, const QString &reason);

    /** @brief 处理指定卡槽程控电源到达目标电压事件。 */
    void handleVoltageReady(int slot, double targetVoltageV, double measuredVoltageV);

    /** @brief 处理指定卡槽程控电源准备失败事件。 */
    void handlePowerPreparationFailed(int slot, const QString &reason);

    /** @brief 返回指定卡槽绑定的程控电源；不存在时返回nullptr。 */
    PowerSupplyService *powerSupplyForSlot(int slot) const;

    /** @brief 处理设备连接变化并保护正在准备的任务。 */
    void handleConnectionStateChanged(int slot, bool connected);

    /** @brief 处理MCU接受START_TEST应答。 */
    void handleTestStartAccepted(int slot, quint32 taskId, quint8 testMode);

    /** @brief 处理MCU拒绝或START_TEST应答超时。 */
    void handleTestStartRejected(int slot,
                                 quint32 taskId,
                                 quint8 result,
                                 const QString &reason);

    /** @brief 处理 MCU 状态事件。 */
    void handleStateChanged(int slot,
                            const BacpRelayTestCodec::StateChanged &state);

    /** @brief 处理 MCU 最终结论。 */
    void handleTestFinished(int slot,
                            const BacpRelayTestCodec::TestFinished &finished);

    /** @brief 处理 MCU 电源设置请求。 */
    void handlePowerRequest(int slot,
                            const BacpRelayTestCodec::PowerRequest &request);

    /** @brief 处理 MCU 故障事件。 */
    void handleFaultEvent(int slot,
                          const BacpRelayTestCodec::FaultEvent &fault);

    /** @brief 运行中电源到压后回送 POWER_APPLIED。 */
    void handlePowerRequestReady(int slot,
                                 double targetVoltageV,
                                 double measuredVoltageV);

    /** @brief 运行中电源准备失败后回送 applied=0。 */
    void handlePowerRequestFailed(int slot, const QString &reason);

    /** @brief 统一处理公共电源到压，仅向当前阶段分发。 */
    void handleSharedVoltageReady(double targetVoltageV, double measuredVoltageV);
    /** @brief 公共电源故障时停止整组，废弃旧回调并关断公共输出。 */
    void failSharedPower(const QString &reason);
    /** @brief 退出一槽；仍有参与槽时不得关闭或取消公共电源。 */
    bool releasePowerForSlot(int slot);
    /** @brief 所有步进槽进入采集阶段后统一开始扫描。 */
    void tryBeginSharedSweep();
    /** @brief 运行期调压须等全部参与槽请求同一目标，禁止抢占公共电源。 */
    void tryPrepareSharedRequest();
    /** @brief 判断同组任务的电压、时序及执行计划是否兼容。 */
    static bool compatibleProfiles(const RelayTestProfile &a, const RelayTestProfile &b);

    bool restoreActiveTask(int slot, const BacpRelayTestCodec::StateChanged &state);
    QSet<int> m_recoverySlots; ///< 待核实身份的历史任务，核实前阻止新批次占用公共电源。
    QSet<int> m_powerSlots;                   ///< 尚未确认关断的参与槽。
    QSet<int> m_sweepReadySlots;              ///< 已进入步进采集阶段的槽。
    SweepContext m_sharedSweep;              ///< 全组只存在一个升压序列。
    quint64 m_groupGeneration = 0;           ///< 丢弃前批次及前阶段的延时回调。
    bool m_sweepStarted = false;
    bool m_sweepVoltagePending = false;
    bool m_sharedRequestPreparing = false;
    bool m_abortingGroup = false;
    bool m_groupFailed = false;
    bool m_initialDispatch = false;

    MeasurementWriter *m_measurementWriter = nullptr;
    QSet<quint32> m_finishingTasks;
    bool m_storageFailed = false;
    DeviceConnectionService *m_connection = nullptr; ///< TCP设备连接服务。
    RelayTestCommandService *m_command = nullptr;     ///< BACP开始命令服务。
    QList<PowerSupplyService *> m_powerSupplies;       ///< 只保存一个公共电源服务。
    QHash<int, PendingStartContext> m_pendingPowerItems; ///< 正在等待各自电源到压的卡槽。
    quint32 m_nextTaskId = 1U;                         ///< 下一个非零任务号。
    QHash<quint32, PendingStartContext> m_waitingStarts; ///< 已下发、等待ACK的任务。
    QHash<quint32, ActiveTaskContext> m_activeTasks;     ///< MCU已接受的运行任务。
    QHash<int, PendingPowerRequest> m_powerRequests;     ///< 运行中等待电源到位的请求。
    QHash<int, SweepContext> m_activeSweeps;             ///< 模式1各槽的Qt主控扫描状态机。
};

#endif // RELAYTESTWORKFLOWSERVICE_H
