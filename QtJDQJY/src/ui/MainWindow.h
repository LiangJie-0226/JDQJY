#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QStackedWidget>
#include <QPushButton>
#include <QLabel>
#include <QByteArray>

class DeviceConnectionService;
class TemplateService;
class HistoryService;
class ReportService;
class TestCaseService;
class RelayTestProfileService;
class RelayTestCommandService;

class TaskExecuteView;
class TemplateView;
class HistoryView;
class TestCaseView;
class SettingsView;
class QDialog;
class QPlainTextEdit;

/**
 * @file MainWindow.h
 * @brief 应用程序主窗口。
 *
 * 负责构建整体界面框架：顶部导航栏、中央堆叠视图区、底部状态栏。
 * 管理TCP连接、BACP会话和继电器业务服务的生命周期，
 * 并协调各子视图（TaskExecuteView、TemplateEditorView 等）之间的导航与信号传递。
 */
class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    void showEvent(QShowEvent *e) override;

private slots:
    /**
     * @brief 切换中央堆叠视图的当前页面。
     * @param index 目标视图索引（0=任务执行, 1=校验报告, 2=型号管理, 3=测试案例）
     */
    void switchView(int index);

    /**
     * @brief 响应「创建任务」请求，弹出 CreateTaskDialog 并更新状态栏。
     */
    void onCreateTaskRequested();

    /**
     * @brief 响应「开始执行」请求，检查设备连接后启动测试控制器。
     */
    void onStartExecutionRequested();

    /**
     * @brief 响应「导出结果」请求（当前为占位提示）。
     */
    void onExportResultsRequested();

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
     * @brief 构建中央堆叠视图，将各功能页加入 QStackedWidget。
     */
    void setupViews();

    /**
     * @brief 构建底部状态栏，显示会话、型号、批次、电压、轮次、时间。
     */
    void setupStatusBar();

    /** @brief 创建独立悬浮的临时TCP二进制日志窗口。 */
    void setupCommunicationLog();

    /** @brief 按时间、方向、长度和十六进制格式追加一条通信日志。 */
    void appendCommunicationLog(const QString &direction, const QByteArray &data);

    /** @brief 追加服务端监听、客户端连接和错误等链路状态日志。 */
    void appendConnectionLog(const QString &category, const QString &message);

    /**
     * @brief 连接各控件与业务对象之间的 Qt 信号/槽。
     */
    void setupConnections();

    QWidget *m_topBar = nullptr;       ///< 顶部导航栏容器
    QStackedWidget *m_stack = nullptr; ///< 中央堆叠视图容器

    QPushButton *m_navTask     = nullptr; ///< 「任务执行」导航按钮
    QPushButton *m_navReport   = nullptr; ///< 「校验报告」导航按钮
    QPushButton *m_navTemplate = nullptr; ///< 「型号管理」导航按钮
    QPushButton *m_navTestCase = nullptr; ///< 「测试案例」导航按钮
    QPushButton *m_navSettings = nullptr; ///< 「系统设置」导航按钮

    QPushButton *m_userMenuButton = nullptr; ///< 当前用户下拉菜单按钮

    QLabel *m_sbSession = nullptr; ///< 状态栏：会话号
    QLabel *m_sbModel = nullptr;   ///< 状态栏：型号名称
    QLabel *m_sbLot = nullptr;     ///< 状态栏：批次号
    QLabel *m_sbVoltage = nullptr; ///< 状态栏：当前电压
    QLabel *m_sbRound = nullptr;   ///< 状态栏：当前轮次
    QLabel *m_sbTime = nullptr;    ///< 状态栏：实时时钟

    QDialog *m_communicationLogDialog = nullptr; ///< 不占用主界面布局的临时通信日志弹窗。
    QPlainTextEdit *m_communicationLogEdit = nullptr; ///< 只读十六进制日志文本框。

    // 业务服务
    DeviceConnectionService *m_connection = nullptr; ///< Qt TCP服务端连接管理。
    RelayTestCommandService *m_relayTestCommand = nullptr; ///< BACP继电器任务命令服务。
    TemplateService *m_templateSvc = nullptr;  ///< 型号库 CRUD
    HistoryService  *m_historySvc = nullptr;   ///< 历史记录搜索
    ReportService   *m_reportSvc = nullptr;    ///< 报告渲染/导出
    TestCaseService *m_testCaseSvc = nullptr;  ///< 测试案例 CRUD
    RelayTestProfileService *m_profileSvc = nullptr; ///< 工作台数据库配置解析

    // Views
    TaskExecuteView *m_taskExec     = nullptr; ///< 任务执行视图
    HistoryView     *m_history      = nullptr; ///< 校验报告视图
    TemplateView    *m_templateView = nullptr; ///< 型号管理视图
    TestCaseView    *m_testCaseView = nullptr; ///< 测试案例视图
    SettingsView    *m_settingsView = nullptr; ///< 系统设置视图
};

#endif // MAINWINDOW_H
