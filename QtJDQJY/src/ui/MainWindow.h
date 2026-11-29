/**
 * @file MainWindow.h
 * @brief 应用程序主窗口。
 *
 * 负责构建整体界面框架：顶部导航栏、中央堆叠视图区、底部状态栏。
 * 管理TCP连接、BACP会话和继电器业务服务的生命周期，
 * 并协调各子视图（TaskExecuteView、TemplateEditorView 等）之间的导航与信号传递。
 */
#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QQuickView>
#include <QByteArray>
#include <QDateTime>
#include <QQueue>
#include <functional>

class QCloseEvent;
class DeviceConnectionService;
class TemplateService;
class HistoryService;
class ReportService;
class TestCaseService;
class RelayTestProfileService;
class RelayTestWorkflowService;
class TaskMetricService;

class TaskExecuteView;
class TemplateView;
class HistoryView;
class TestCaseView;
class SettingsView;
class QQuickItem;
class QTimer;

class MainWindow : public QQuickView
{
    Q_OBJECT
public:
    MainWindow();
    ~MainWindow() override;

protected:
    /** @brief 试验运行中关闭窗口前先确认；下位机会因通信中断安全停止，但未完成的试验会记为中止。 */
    void closeEvent(QCloseEvent *event) override;

private slots:
    void showCommunicationLog();
    void relogin();
    void loginFromHome();
    void saveDisplayMode(const QString &mode);
    /**
     * @brief 切换中央堆叠视图的当前页面。
     * @param index 目标视图索引（0=任务执行, 1=校验报告, 2=型号管理, 3=测试案例）
     */
    void switchView(int index);

    /**
     * @brief 设备连接状态变化时在底部状态栏显示简要提示。
     * @param slot 设备槽位(0..N-1，-1表示未定位)
     * @param connected true 表示设备已连接，false 表示断开
     */
    void onConnectionStateChanged(int slot, bool connected);

    /**
     * @brief 接收并记录错误信息，同时在状态栏显示5秒提示。
     * @param slot 设备槽位(未定位时为-1)
     * @param msg 错误描述文本
     */
    void onErrorOccurred(int slot, const QString &msg);

    /** @brief 把客户端发来的原始字节追加到临时通信日志窗口。 */
    void onRawDataReceived(int slot, const QByteArray &data);

    /** @brief 把Qt发出的原始字节追加到临时通信日志窗口。 */
    void onRawDataSent(int slot, const QByteArray &data);

    /** @brief 心跳超时：无数据到达，指示灯转灰。 */
    void onHeartbeatTimeout();

    /** @brief 心跳闪烁结束：指示灯从亮绿降为稳绿。 */
    void onHeartbeatFlashEnd();

    /** @brief 调试面板发送按钮：解析HEX输入并下发。 */
    void onDebugSendClicked(int slot, const QString &text);
    void clearCommunicationLog();
    /** @brief 用户在“试验进行中”确认框里选择继续后，执行被拦下的退出动作。 */
    void runBusyAction();

private:
    /**
     * @brief 初始化业务服务：日志、数据库、设备客户端、测试控制器。
     */
    void setupServices();

    /**
     * @brief 构建顶部导航栏：品牌区、标签菜单、右侧用户操作。
     */
    void setupTopBar();

    /**
     * @brief 构建中央堆叠视图，连接 QML 功能页与业务服务。
     */
    void setupViews();

    /**
     * @brief 构建底部状态栏，显示会话、型号、批次、电压、轮次、时间。
     */
    void setupStatusBar();
    void setStatusField(const char *field, const QString &value);
    void showStatusMessage(const QString &message, int durationMs);
    QQuickItem *m_statusView = nullptr;
    QTimer *m_statusMessageTimer = nullptr;

    /** @brief 创建独立悬浮的临时TCP二进制日志窗口。 */
    void setupCommunicationLog();
    void setLogHeartbeat(const QString &state, const QString &message);

    /** @brief 将指定工位的一条收发报文及协议说明追加到通信日志悬浮窗。 */
    void appendCommunicationLog(int slot, bool sentByServer, const QByteArray &data,
                                 const QDateTime &receivedAt = QDateTime());

    /** @brief 追加服务端监听、客户端连接和错误等链路状态日志。 */
    void appendConnectionLog(const QString &category, const QString &message,
                             const QDateTime &occurredAt = QDateTime());

    /** @brief 通信日志页当前是否显示在界面上。 */
    bool logPageVisible() const;
    /** @brief 把日志页不可见期间缓存的日志按到达顺序补写入页面。 */
    void flushPendingLogs();
    /** @brief 延迟刷新历史列表：同一轮事件循环内多个工位结束只刷新一次。 */
    void scheduleHistoryReload();

    /** @brief 是否有工位正在执行试验或等待下位机确认启动。 */
    bool isTestBusy() const;
    /** @brief 弹出“试验进行中”确认框，用户选择继续后执行 proceed。 */
    void confirmWhileBusy(const QString &prompt, std::function<void()> proceed);
    /** @brief 不再确认，直接关闭子窗口、注销并弹出登录框。 */
    void performRelogin();
    bool ensureLoggedIn();
    void refreshAccount();
    bool m_loginOpen = false;
    std::function<void()> m_busyProceed; ///< 确认“继续退出”后要执行的动作。
    bool m_closeApproved = false;        ///< 已确认在试验运行中关闭窗口。

    /** @brief 日志页不可见时暂存的一条收发报文。 */
    struct PendingFrame {
        int slot = -1;
        bool sentByServer = false;
        QDateTime receivedAt;
        QByteArray data;
    };

    /** @brief 日志页不可见时暂存的一条链路状态日志。 */
    struct PendingConnection {
        QDateTime occurredAt;
        QString category;
        QString message;
    };

    /**
     * @brief 连接各控件与业务对象之间的 Qt 信号/槽。
     */
    void setupConnections();
    Q_SLOT void prepareReportRetry(const QString &subTaskId);
    Q_SLOT void previewBatchReportRetry(const QString &subTaskId);
    Q_SLOT void confirmBatchReportRetry(const QVariant &selectedIds);
    QString m_retryBatchId;

    QQuickItem *m_navigation = nullptr; ///< 自适应主导航。

    QQuickItem *m_logPage = nullptr; ///< 主窗口持有的通信日志页面。
    QQueue<PendingFrame> m_pendingFrames;           ///< 日志页不可见时暂存的报文，有界。
    QQueue<PendingConnection> m_pendingConnections; ///< 日志页不可见时暂存的链路日志，有界。
    bool m_historyReloadPending = false;            ///< 是否已安排延迟刷新历史列表。

    /* 心跳指示 */
    QTimer *m_heartbeatTimeout = nullptr;   ///< 心跳超时定时器（5s无数据→灰）
    QTimer *m_heartbeatFlash = nullptr;     ///< 心跳闪烁定时器（150ms亮绿→稳绿）

    /* 协议调试 */
    // 业务服务
    DeviceConnectionService *m_connection = nullptr; ///< Qt TCP服务端连接管理。
    RelayTestWorkflowService *m_testWorkflow = nullptr; ///< 试验启动流程编排服务。
    TemplateService *m_templateSvc = nullptr;  ///< 型号库 CRUD
    HistoryService  *m_historySvc = nullptr;   ///< 历史记录搜索
    ReportService   *m_reportSvc = nullptr;    ///< 报告渲染/导出
    TestCaseService *m_testCaseSvc = nullptr;  ///< 测试案例 CRUD
    RelayTestProfileService *m_profileSvc = nullptr; ///< 工作台数据库配置解析
    TaskMetricService *m_metricSvc = nullptr; ///< 工作台与报告共用任务指标详情

    // Views
    TaskExecuteView *m_taskExec     = nullptr; ///< 任务执行视图
    HistoryView     *m_history      = nullptr; ///< 校验报告视图
    TemplateView    *m_templateView = nullptr; ///< 型号管理视图
    TestCaseView    *m_testCaseView = nullptr; ///< 测试案例视图
    SettingsView    *m_settingsView = nullptr; ///< 系统设置视图
};

#endif // MAINWINDOW_H
