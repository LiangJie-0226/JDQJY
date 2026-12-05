/**
 * @file TaskExecuteView.h
 * @brief UIv3实验工作台视图。
 *
 * 页面采用8个继电器工位卡片：初始仅1个工位显示识别结果，其余工位
 * 显示“未识别”。校验和任务执行过程统一显示在卡片顶部，不使用弹窗。
 *
 * 工作台启动一项试验的固定调用顺序：
 * 1. reloadCatalog()：读取数据库中的全部启用型号及其关联案例；
 * 2. resolveCurrentSelection()：生成当前工位不可变的执行快照；
 * 3. startValidation()：锁定配置并请求业务层执行MCU综合校验；
 * 4. startExecutionRequested()：请求MainWindow通过业务服务下发BACP开始命令；
 * 5. onTestStarted()/onTestFinished()：根据MCU反馈更新卡片并闭合持久化记录。
 *
 * 本类只负责工作台交互、状态展示和执行记录生命周期，不直接编码协议字节流。
 */
#ifndef TASKEXECUTEVIEW_H
#define TASKEXECUTEVIEW_H

#include <QObject>
#include <QSet>
#include <QHash>
#include <QList>
#include <QPointer>
#include <QVector>
#include <QString>

#include "model/RelayTestProfile.h"
#include "model/TestPlan.h"

class QLabel;
class QQuickItem;
class QVariant;
class QPushButton;
class RelayTestProfileService;
class RelayTestWorkflowService;
class TaskMetricService;
class TaskMetricDialog;

class TaskExecuteView : public QObject
{
    Q_OBJECT
public:
    /**
     * @brief 构造实验工作台视图。
     * @param profileService 型号/案例/指标配置服务（不接管所有权）
     * @param metricService 指标详情服务（不接管所有权）
     * @param page 工作台页面的根项
     * @param workflow 试验流程服务（不接管所有权）；停止试验和步进电压显示需要它，
     *                   由主窗口显式传入，不从对象树上按类型查找
     * @param parent 父对象
     */
    explicit TaskExecuteView(RelayTestProfileService *profileService,
                             TaskMetricService *metricService,
                             QQuickItem *page,
                             RelayTestWorkflowService *workflow = nullptr,
                             QObject *parent = nullptr);

    /**
     * @brief 返回指定工位的完整任务配置快照。
     * @param slot 零基工位编号，范围0～7。
     * @return 工位有效时返回对应快照；无效时返回只读空快照。
     */
    const RelayTestProfile &profileForSlot(int slot) const;

    /**
     * @brief 是否有工位正在执行试验或等待下位机确认启动。
     * @return 存在运行中或待启动的工位时返回 true；退出登录、关闭窗口前据此确认。
     */
    bool isBusy() const;

public slots:
    /**
     * @brief 重新读取数据库全部启用型号、案例关联和指标配置。
     *
     * 这是工作台准备试验配置的第一个入口。
     */
    void reloadCatalog();

    /**
     * @brief 第slot路测试被MCU接受后建立执行记录并切换卡片状态。
     * @param slot 零基工位编号。
     * @param protocolTaskId BACP任务流水号，用于后续结果关联。
     */
    QString reportRetryBlockReason(int slot) const;
    bool prepareBatchReportRetry(const QList<int> &slotIndices, const QList<RelayTestProfile> &profiles, QString *error,
                                 const QHash<int, QString> &originalReports = {});
    QHash<int, QString> originalReportsForRetry() const { return m_originalReports; }
    bool prepareReportRetry(int preferredSlot, const RelayTestProfile &profile, QString *error);
    void onTestRestored(int slot, quint32 taskId, const QString &calibTaskId,
                        const QString &subTaskId, const RelayTestProfile &profile);
    void onTestStarted(int slot,
                       quint32 protocolTaskId,
                       const QString &calibTaskId,
                       const QString &subTaskId);

    /** @brief 开始命令发送失败、被MCU拒绝或应答超时时恢复工作台状态。 */
    void onTestStartFailed(int slot, const QString &reason);

    /**
     * @brief 接收未来TEST_FINISHED解析结果并闭合任务持久化生命周期。
     * @param slot 零基工位编号。
     * @param passed 整体任务是否合格。
     * @param completedCycles 实际完成轮次。
     * @param failMetricMask 不合格指标位掩码。
     */
    void onTestFinished(int slot,
                        bool passed,
                        int completedCycles,
                        quint16 failMetricMask);

    /** @brief 接收 STATE_CHANGED 事件并刷新卡片状态/步骤文本。 */
    void onStateChanged(int slot,
                        quint8 state,
                        quint8 stepOrder,
                        quint16 cycleIndex,
                        quint16 progressPermille);

    /** @brief 第 slot 路嵌入式设备连接状态变化，按槽位更新对应卡片。 */
    void onConnectionStateChanged(int slot, bool connected);

signals:
    /**
     * @brief 启动前校验通过后，请求业务层下发开始试验命令。
     * @param slotIndices 本次批次中已经完成校验的零基工位编号集合。
     */
    void startExecutionRequested(const QList<int> &slotIndices);
private slots:
    /** @brief 响应单台/8工位显示模式切换。 */
    void handleModeButtonClicked();

    /** @brief 响应统一的“校验/开始任务”按钮。 */
    void handleActionButtonClicked();
    void selectBatchCase(int caseId);
    /** @brief 响应工具栏“停止试验”：列出运行中的工位，等用户确认。 */
    void handleStopRequested();
    /** @brief 用户确认停止后，向勾选的工位下发停止命令。 */
    void confirmStopRequested(const QVariant &slots);
    void refreshConfigurationPreview();
    void saveConfigurationPage();
    void closeConfigurationPage();
    void showSlotConfiguration(int slotIndex);
    void openOverviewDetails(int slot);
    /** @brief 选中指定的已识别工位。 */
    void selectSlot(int slotIndex);

private:
    /** @brief 一个工位独立持有的配置、校验、连接和执行状态。 */
    struct SlotExecutionContext
    {
        TestPlan plan;                  ///< 当前工位测试计划。
        RelayTestProfile profile;       ///< 数据库与XML解析后的不可变执行快照。
        QString dutSerial;              ///< 当前工位录入的真实DUT序列号。
        QString subTaskId;              ///< 当前运行子任务UUID。
        quint32 protocolTaskId = 0U;    ///< 当前BACP任务流水号。
        int validationIndex = 0;        ///< 校验步骤索引，后续用于逐项硬件指令应答。
        bool profileLoaded = false;     ///< 配置快照是否解析成功。
        bool connected = false;         ///< 对应嵌入式客户端是否在线。
        bool validated = false;         ///< 当前临时校验或后续硬件校验是否通过。
        bool startPending = false;      ///< 已下发开始请求，正在等待MCU应答。
        bool recognized = false;
        QString status;
        QString exceededMetrics;
        int progressPermille = 0;
        int completedRounds = 0;
        int taskRounds = 0;
        bool running = false;           ///< 当前工位是否正在执行任务。
    };

    /** @brief 构建工作台整体布局。 */
    void buildUi(QQuickItem *page);

    /** @brief 创建8张工位卡片并建立卡片信号连接。 */

    void setToolbarProperty(const char *name, const QVariant &value);

    /** @brief 返回本次单台或8工位批次中可参加实验的卡槽。 */
    QList<int> participatingSlots() const;

    /** @brief 型号选择变化后重新生成当前工位配置快照。 */
    void handleRelayTypeChanged(int slot, int templateId);

    /** @brief 测试案例变化后重新生成当前工位配置快照。 */
    void handleTestPlanChanged(int slot, int testCaseId);


    /** @brief 打开指定工位当前任务的指标计算详情弹框。 */
    void showTaskMetrics(int slotIndex);

    void refreshOverview();
    void refreshStationProgress(int slot);
    void setStationStatus(int slot, const QString &status);

    /**
     * @brief 锁定型号、案例选择器并请求MCU综合校验。
     */
    void startValidation();

    /** @brief 清除当前工位已有校验结果。 */
    void invalidateValidation();

    /** @brief 将指定数据库型号写入当前卡片并加载其关联案例。 */
    void applyModelOption(const RelayModelOption &option, int preferredCaseId = -1);

    /** @brief 解析当前型号和案例，生成任务配置快照。 */
    bool resolveCurrentSelection();

    /** @brief 根据当前方案生成执行步骤名称。 */
    QString executionStepText(int slot, int state) const;

    /** @brief 更新标题栏当前继电器摘要。 */
    void refreshCurrentRelaySummary();

    /** @brief 返回当前选中工位的可写执行上下文。 */
    SlotExecutionContext &currentContext();

    /** @brief 返回当前选中工位的只读执行上下文。 */
    const SlotExecutionContext &currentContext() const;

    /** @brief 按工位状态刷新顶部操作按钮文字和可用状态。 */
    void refreshActionButton();

    QSet<int> m_reportRetrySlots; ///< 非空时多工位启动仅包含用户确认的复测工位。
    QSet<int> m_stopRequestedSlots; ///< 已下发人工停止、等待下位机收尾的工位。
    QSet<int> m_pendingStationProgress; ///< 等待在本轮事件循环结束后刷新进度的工位。
    bool m_stationProgressScheduled = false;
    RelayTestProfileService *m_profileService = nullptr; ///< 数据库任务配置服务
    RelayTestWorkflowService *m_workflow = nullptr; ///< 试验流程服务，由主窗口注入
    TaskMetricService *m_metricService = nullptr; ///< 工作台/报告共用指标详情服务
    QList<RelayModelOption> m_catalog;  ///< 当前启用型号及关联案例目录
    QVector<SlotExecutionContext> m_slotContexts = QVector<SlotExecutionContext>(8); ///< 8工位独立状态。
    QList<int> m_validationSlots;      ///< 本次综合校验并启动的不可变卡槽集合。
    int m_currentSlot = 0;              ///< 当前选中工位
    QHash<int, QString> m_originalReports;
    int m_sharedCaseId = -1;            ///< 工作台统一选择的测试案例
    bool m_singleMode = false;          ///< 是否为单台铺满模式

    QQuickItem *m_workbench = nullptr;
    QQuickItem *m_configuration = nullptr;
    QQuickItem *m_overview = nullptr;
    QQuickItem *m_toolbar = nullptr;
    QHash<int, QPointer<TaskMetricDialog>> m_metricDialogs; ///< 每工位常驻的任务详情弹框

};

#endif // TASKEXECUTEVIEW_H
