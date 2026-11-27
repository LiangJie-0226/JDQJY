/**
 * @file MainWindow.cpp
 * @brief MainWindow 实现：界面框架搭建、服务装配与信号接线。
 *
 * 构造顺序：setupServices → setupTopBar → setupViews → setupCommunicationLog
 * → setupStatusBar → setupConnections，随后加载主题、按屏幕尺寸自适应窗口，
 * 并同步启动 TCP 服务端监听 6000 端口。
 */
#include "MainWindow.h"
#include "ui/view/TaskExecuteView.h"
#include "ui/view/TemplateView.h"
#include "ui/view/HistoryView.h"
#include "ui/view/TestCaseView.h"
#include "ui/view/SettingsView.h"
#include "ui/view/LoginDialog.h"

#include "service/AuthService.h"
#include "comm/DeviceConnectionService.h"
#include "service/TemplateService.h"
#include "service/HistoryService.h"
#include "service/ReportService.h"
#include "service/TestCaseService.h"
#include "service/RelayTestProfileService.h"
#include "service/TaskMetricService.h"
#include "service/RelayTestCommandService.h"
#include "service/PowerSupplyService.h"
#include "service/RelayTestWorkflowService.h"
#include "util/Logger.h"
#include "util/Settings.h"
#include "protocol/BacpProtocolFormatter.h"

#include <QTimer>
#include <QDateTime>
#include <QQuickItem>
#include "ui/DisplayMode.h"
#include <QScreen>
#include <QGuiApplication>
#include "protocol/BacpHeartbeatCodec.h"

// 顶栏左侧的品牌方块图标（青→蓝→紫渐变 + 圆角 8px）。
// UIv3 logo-dot: 32×32 圆角方块，青色渐变 + 'R' 字母 + 1px 描边
namespace {

/**
 * @brief 加载 SVG 导航图标并按状态着色。
 * @param path SVG 资源路径
 * @param size 输出图标尺寸（默认 18×18）
 * @return 含 Normal/Active、On/Off 四态的 QIcon
 *
 * 将 SVG 内的占位色替换为目标色后渲染，为不同交互状态生成独立 pixmap。
 */


/**
 * @brief 取用户菜单显示名。
 * @param user 当前用户
 * @return 用户名，缺省时依次回退 displayName / "未登录"
 */
QString userMenuName(const User &user)
{
    if (!user.username.trimmed().isEmpty())
        return user.username.trimmed();
    if (!user.displayName.trimmed().isEmpty())
        return user.displayName.trimmed();
    return QStringLiteral("未登录");
}

/**
 * @brief 取用户角色的中文显示文本。
 * @param user 当前用户
 * @return "管理员"/"操作员"，缺省时回退 displayName / "访客"
 */
QString userMenuRole(const User &user)
{
    if (user.userRole() == UserRole::Administrator)
        return QStringLiteral("管理员");
    if (user.userRole() == UserRole::Operator)
        return QStringLiteral("操作员");
    if (!user.displayName.trimmed().isEmpty())
        return user.displayName.trimmed();
    return QStringLiteral("访客");
}

/**
 * @brief 判断当前登录用户是否有权访问系统设置页。
 * @return 仅 admin 角色返回 true
 */
bool canOpenSystemSettings()
{
    return AuthService::instance()->currentUser().userRole()
        == UserRole::Administrator;
}

/**
 * @brief 生成圆形用户头像图标（青色底 + 首字母）。
 * @param name 用户名，取首字符大写；为空显示 "?"
 * @return 24×24 自绘头像 QIcon
 */


/** @brief 顶栏品牌图标：32×32 圆角方块，青色渐变底 + "R" 字母（自绘）。 */

}

/**
 * @brief 构造函数：装配服务与 UI、启动 TCP 服务端并自适应屏幕尺寸。
 */
MainWindow::MainWindow()
{
    setResizeMode(QQuickView::SizeRootObjectToView);
    setInitialProperties({{"touchMode", DisplayMode::touchEnabled()}});
    setSource(QUrl(QStringLiteral("qrc:/qml/MainPage.qml")));
    if (!rootObject()) {
        Logger::error("MainWindow", tr("无法加载主界面。"));
        return;
    }

    setupServices();
    setupTopBar();
    setupViews();
    setupCommunicationLog();
    setupStatusBar();
    setupConnections();

    setTitle(tr("继电器智能校验装置"));

    // 10.1寸屏幕适配：根据可用屏幕尺寸自动调整窗口大小
    // Windows 缩放（DPI）已在 main() 中通过 HighDpiScaleFactorRoundingPolicy 处理
    if (const QScreen *screen = QGuiApplication::primaryScreen()) {
        const QRect avail = screen->availableGeometry(); // 排除任务栏
        const int w = avail.width();
        const int h = avail.height();

        // 按逻辑工作区限宽，避免高 DPI 下窗口最小尺寸超过屏幕。
        setMinimumSize(QSize(qMin(720, qMax(1, w - 24)), qMin(460, qMax(1, h - 48))));

        if (w <= 1280 || h <= 800) {
            // 小屏（10.1寸 1280×800 及更低）：直接最大化，充分利用屏幕且不留白边
            setWindowState(Qt::WindowMaximized);
        } else if (w <= 1440 || h <= 900) {
            // 中屏：窗口 1200×750，居中
            int winW = qMin(1200, w - 40);
            int winH = qMin(750,  h - 40);
            resize(winW, winH);
            setPosition(avail.center() - QPoint(winW / 2, winH / 2));
        } else {
            // 大屏：1280×800，居中
            resize(1280, 800);
            setPosition(avail.center() - QPoint(640, 400));
        }
    } else {
        setMinimumSize(QSize(720, 460));
        resize(1024, 640); // fallback
    }

    /*
     * 主窗口服务和信号连接建立完成后立即启动TCP服务端。
     * QTcpServer监听本身是非阻塞操作，不需要延迟定时器；同步取得返回值可以保证
     * "等待客户端连接"状态出现前，Windows上确实已经存在监听端口。
     * 监听端口取自 Settings::devicePort()（设置页可改），不再硬编码。
     */
    const quint16 listenPort = static_cast<quint16>(Settings::instance()->devicePort());
    if (m_connection != nullptr) {
        if (m_connection->startTcpServer(listenPort)) {
            const QString addr = QStringLiteral("0.0.0.0:%1").arg(listenPort);
            Logger::info("MainWindow", QStringLiteral("TCP服务端已监听 %1").arg(addr));
            appendConnectionLog(QStringLiteral("SERVER"),
                                QStringLiteral("开始监听 %1，等待客户端连接").arg(addr));
        } else {
            Logger::error("MainWindow", QStringLiteral("TCP服务端监听0.0.0.0:%1失败").arg(listenPort));
            appendConnectionLog(QStringLiteral("ERROR"),
                                QStringLiteral("监听 0.0.0.0:%1 失败，请检查端口占用").arg(listenPort));
            showStatusMessage(QStringLiteral("TCP %1端口监听失败，请检查端口占用").arg(listenPort), 5000);
        }
    }

    // 启动 1 秒定时器，刷新状态栏时钟显示
    auto *clock = new QTimer(this);
    const auto refreshClock = [this] {
        setStatusField("clockText", "时间 " + QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss"));
    };
    refreshClock();
    connect(clock, &QTimer::timeout, this, refreshClock);
    clock->start(1000);
}

MainWindow::~MainWindow() = default;

/**
 * @brief 初始化业务服务：设备连接、模板/报表/历史/案例/配置解析。
 *
 * 数据库已在 main() 中由 Schema::ensureInitialized() 完成打开/迁移/建表/种子，
 * 日志也已在 main() 初始化，此处不再重复。
 * 全部 parent=this，依赖 QObject 父子销毁机制自动释放。
 */
void MainWindow::setupServices()
{
    /* 连接服务只维护TCP，不承载继电器试验业务状态。 */
    m_connection = new DeviceConnectionService(this);

    /* 底层命令与公共程控电源由流程服务编排，主窗口不保存中间状态。 */
    auto *relayTestCommand = new RelayTestCommandService(m_connection, this);
    QList<PowerSupplyService *> powerSupplies;
    powerSupplies.append(new PowerSupplyService(0, this));
    m_testWorkflow = new RelayTestWorkflowService(
        m_connection, relayTestCommand, powerSupplies, this);
    m_templateSvc = new TemplateService(this);
    m_historySvc = new HistoryService(this);
    m_reportSvc = new ReportService(this);
    m_testCaseSvc = new TestCaseService(this);
    m_profileSvc = new RelayTestProfileService(this);
    m_metricSvc = new TaskMetricService(this);
}

/**
 * @brief 构建顶部导航栏（UIv3，高 56px）。
 *
 * 左：32×32 logo-dot（青色渐变 + 'R'）+ 单行标题；
 * 中：5 个互斥 nav-tab（SVG 图标 + 文字）；
 * 右：当前登录用户菜单（含退出登录与重新登录流程）。
 */
void MainWindow::setupTopBar()
{
    m_navigation = rootObject()->findChild<QQuickItem *>(QStringLiteral("mainHeader"));
    if (auto *page = m_navigation) {
        const auto &user = AuthService::instance()->currentUser();
        page->setProperty("settingsAllowed", canOpenSystemSettings());
        page->setProperty("accountName", userMenuName(user));
        page->setProperty("accountRole", userMenuRole(user));
        page->setProperty("displayMode", DisplayMode::current());
        connect(page, SIGNAL(pageRequested(int)), this, SLOT(switchView(int)));
        connect(page, SIGNAL(logRequested()), this, SLOT(showCommunicationLog()));
        connect(page, SIGNAL(logoutConfirmed()), this, SLOT(relogin()));
        connect(page, SIGNAL(displayModeRequested(QString)), this, SLOT(saveDisplayMode(QString)));
    }
}

void MainWindow::saveDisplayMode(const QString &mode)
{
    if (mode != QStringLiteral("auto") && mode != QStringLiteral("touch")
        && mode != QStringLiteral("desktop"))
        return;
    Settings::instance()->setValue(QStringLiteral("ui/displayMode"), mode);
    const bool touch = DisplayMode::touchEnabled();
    rootObject()->setProperty("touchMode", touch);
    // 测量详情可能与工作台同时打开，显示密度需要同步更新。
    for (auto *window : QGuiApplication::topLevelWindows()) {
        if (window->transientParent() != this)
            continue;
        if (auto *view = qobject_cast<QQuickView *>(window)) {
            if (auto *detail = view->rootObject())
                detail->setProperty("touchMode", touch);
        }
    }
    if (auto *page = m_navigation)
        page->setProperty("displayMode", mode);
}

void MainWindow::relogin()
{
    for (auto *window : QGuiApplication::topLevelWindows()) {
        if (window->transientParent() == this)
            window->close();
    }
    AuthService::instance()->logout();
    hide();
    LoginDialog login(this);
    if (!login.exec()) {
        QCoreApplication::quit();
        return;
    }
    if (auto *page = m_navigation) {
        const auto &user = AuthService::instance()->currentUser();
        page->setProperty("accountName", userMenuName(user));
        page->setProperty("accountRole", userMenuRole(user));
        page->setProperty("settingsAllowed", canOpenSystemSettings());
    }
    if (!canOpenSystemSettings() && rootObject()->property("currentPage").toInt() == 4)
        switchView(0);
    show();
}

/**
 * @brief 创建五个功能子视图并接入统一的 QML 页面栈。
 *
 * 索引约定：0=任务执行 1=校验报告 2=型号管理 3=测试案例 4=系统设置。
 */
void MainWindow::setupViews()
{
    auto *root = rootObject();
    m_taskExec = new TaskExecuteView(m_profileSvc, m_metricSvc,
        root->findChild<QQuickItem *>(QStringLiteral("workbenchPage")), this);
    m_history = new HistoryView(m_historySvc, m_reportSvc, m_profileSvc, m_metricSvc,
        root->findChild<QQuickItem *>(QStringLiteral("historyPage")), this);
    m_templateView = new TemplateView(m_templateSvc,
        root->findChild<QQuickItem *>(QStringLiteral("modelsPage")), this);
    m_testCaseView = new TestCaseView(m_testCaseSvc,
        root->findChild<QQuickItem *>(QStringLiteral("testCasesPage")), this);
    m_settingsView = new SettingsView(
        root->findChild<QQuickItem *>(QStringLiteral("settingsPage")), this);
}

/**
 * @brief 构建底部状态栏。
 *
 * 依次排布会话、型号、批次、电压、轮次标签，时间标签固定在右侧，
 * 由 1 秒定时器刷新。
 */
void MainWindow::setupStatusBar()
{
    m_statusView = rootObject()->findChild<QQuickItem *>(QStringLiteral("mainStatus"));
    m_statusMessageTimer = new QTimer(this);
    m_statusMessageTimer->setSingleShot(true);
    connect(m_statusMessageTimer, &QTimer::timeout, this, [this] {
        setStatusField("message", QString());
    });
}

void MainWindow::setStatusField(const char *field, const QString &value)
{
    if (auto *page = m_statusView)
        page->setProperty(field, value);
}

void MainWindow::showStatusMessage(const QString &message, int durationMs)
{
    setStatusField("message", message);
    m_statusMessageTimer->start(durationMs);
}

/** @brief 将主界面的通信日志连接到现有日志和调试入口。 */
void MainWindow::setupCommunicationLog()
{
    m_logPage = rootObject()->findChild<QQuickItem *>(QStringLiteral("communicationLogPage"));
    if (auto *page = m_logPage) {
        connect(page, SIGNAL(sendRequested(int,QString)), this, SLOT(onDebugSendClicked(int,QString)));
        connect(page, SIGNAL(clearRequested()), this, SLOT(clearCommunicationLog()));
    }

    m_heartbeatTimeout = new QTimer(this);
    m_heartbeatTimeout->setSingleShot(true);
    m_heartbeatTimeout->setInterval(5000);
    connect(m_heartbeatTimeout, &QTimer::timeout,
            this, &MainWindow::onHeartbeatTimeout);

    m_heartbeatFlash = new QTimer(this);
    m_heartbeatFlash->setSingleShot(true);
    m_heartbeatFlash->setInterval(150);
    connect(m_heartbeatFlash, &QTimer::timeout,
            this, &MainWindow::onHeartbeatFlashEnd);

}

void MainWindow::showCommunicationLog()
{
    switchView(5);
}

/** @brief 将指定工位的通信方向、BACP字段说明和HEX原文写入悬浮日志窗。 */
void MainWindow::appendCommunicationLog(int slot,
                                        bool sentByServer,
                                        const QByteArray &data)
{
    auto *page = m_logPage;
    if (!page || data.isEmpty())
        return;
    const QString station = slot >= 0 ? tr("工位 #%1").arg(slot + 1) : tr("未识别工位");
    const QString direction = sentByServer ? QStringLiteral("QT → MCU") : QStringLiteral("MCU → QT");
    const auto frames = BacpProtocolFormatter::inspect(data);
    for (const auto &frame : frames) {
        QStringList fields;
        for (const auto &field : frame.fields) {
            fields.append(QStringLiteral("%1  %2  %3  %4")
                .arg(field.offset, field.rawBytes, field.fieldName, field.parsedValue));
        }
        const QVariant entry = QVariantMap{
            {"timestamp", QDateTime::currentDateTime().toString("hh:mm:ss.zzz")},
            {"direction", direction},
            {"directionCode", sentByServer ? QStringLiteral("TX") : QStringLiteral("RX")},
            {"station", station},
            {"byteCount", frame.rawFrame.size()},
            {"summary", frame.commandName},
            {"details", QStringLiteral("%1 · %2 · CRC %3\n%4")
                .arg(frame.testMode, frame.result, frame.crcStatus, fields.join(QLatin1Char('\n')))},
            {"hex", QString::fromLatin1(frame.rawFrame.toHex(' ').toUpper())}
        };
        QMetaObject::invokeMethod(page, "appendFrame", Q_ARG(QVariant, entry));
    }
}

/** @brief 向悬浮窗口追加一条不含协议数据的TCP连接状态日志。 */
void MainWindow::appendConnectionLog(const QString &category,
                                     const QString &message)
{
    auto *page = m_logPage;
    if (!page || message.isEmpty())
        return;
    const QVariant entry = QStringLiteral("[%1] %2 | %3")
        .arg(QDateTime::currentDateTime().toString("hh:mm:ss.zzz"), category, message);
    QMetaObject::invokeMethod(page, "appendConnection", Q_ARG(QVariant, entry));
}

/** @brief 显示嵌入式到Qt方向的原始字节，按槽位区分设备，并刷新心跳指示灯。 */
void MainWindow::onRawDataReceived(int slot, const QByteArray &data)
{
    /* 纯 BACP 心跳帧只更新 LED 指示灯，不写入日志（避免高频刷屏）。 */
    if (!BacpHeartbeatCodec::looksLikeHeartbeat(data))
        appendCommunicationLog(slot, false, data);

    /* 收到任何下行数据即视为链路活跃：绿灯闪烁并重启超时检测。 */
    if (!data.isEmpty()) {
        setLogHeartbeat(QStringLiteral("active"), tr("心跳正常"));
        m_heartbeatTimeout->start();
        m_heartbeatFlash->start();
    }
}

/** @brief 显示Qt到嵌入式方向的原始字节，按槽位区分设备。 */
void MainWindow::onRawDataSent(int slot, const QByteArray &data)
{
    appendCommunicationLog(slot, true, data);
}

/** @brief 心跳超时（5s无下行数据）：指示灯转灰。 */
void MainWindow::onHeartbeatTimeout()
{
    setLogHeartbeat(QStringLiteral("lost"), tr("心跳超时"));
}

void MainWindow::onHeartbeatFlashEnd()
{
    setLogHeartbeat(QStringLiteral("idle"), tr("心跳正常"));
}

void MainWindow::setLogHeartbeat(const QString &state, const QString &message)
{
    if (auto *page = m_logPage) {
        page->setProperty("heartbeatState", state);
        page->setProperty("heartbeatText", message);
    }
}

void MainWindow::clearCommunicationLog()
{
    if (auto *page = m_logPage)
        QMetaObject::invokeMethod(page, "clearLogs");
}

/** @brief 解析HEX输入并向目标槽位发送原始BACP帧。 */
void MainWindow::onDebugSendClicked(int slot, const QString &text)
{
    const QString hexText = text.trimmed();
    if (hexText.isEmpty())
        return;

    /* 支持空格/逗号/无分隔的HEX输入，如 "BA0110" 或 "BA 01 10"。 */
    QString clean = hexText;
    clean.remove(QLatin1Char(' '));
    clean.remove(QLatin1Char(','));
    if (clean.size() % 2 != 0) {
        appendConnectionLog(tr("调试"), tr("HEX长度为奇数，无法解析"));
        return;
    }

    QByteArray frame;
    for (int i = 0; i < clean.size(); i += 2) {
        bool ok = false;
        const quint8 byte = clean.mid(i, 2).toUInt(&ok, 16);
        if (!ok) {
            appendConnectionLog(tr("调试"), tr("HEX解析失败: %1").arg(clean.mid(i, 2)));
            return;
        }
        frame.append(char(byte));
    }

    if (slot < 0 || slot >= 8 || frame.isEmpty())
        return;
    if (m_connection != nullptr && m_connection->sendRawData(slot, frame)) {
        appendConnectionLog(tr("调试"), tr("已发送 %1 字节到 slot=%2")
                                .arg(frame.size()).arg(slot));
    } else {
        appendConnectionLog(tr("调试"), tr("发送失败 slot=%1（无此槽位连接）").arg(slot));
    }
}

/**
 * @brief 集中连接各控件与业务对象之间的 Qt 信号/槽。
 *
 * 当前阶段只接入 TCP 连接状态与原始数据日志，不发送任何测试业务命令；
 * 型号/案例变更信号转发给工作台以触发目录重载。
 */
void MainWindow::setupConnections()
{
    /* 工作台只提交工位和不可变配置快照，启动时序全部由流程服务执行。 */
    connect(m_taskExec, &TaskExecuteView::startExecutionRequested,
            this, [this](const QList<int> &slotIndices) {
        QList<RelayTestProfile> profiles;
        profiles.reserve(slotIndices.size());
        for (int slot : slotIndices)
            profiles.append(m_taskExec->profileForSlot(slot));
        m_testWorkflow->startBatch(slotIndices, profiles);
    });
    // 嵌入式TCP客户端连接状态和网络错误 → 主窗口。
    connect(m_connection, &DeviceConnectionService::connectionStateChanged,
            this, &MainWindow::onConnectionStateChanged);
    connect(m_connection, &DeviceConnectionService::errorOccurred,
            this, &MainWindow::onErrorOccurred);
    connect(m_connection, &DeviceConnectionService::rawDataReceived,
            this, &MainWindow::onRawDataReceived);
    connect(m_connection, &DeviceConnectionService::rawDataSent,
            this, &MainWindow::onRawDataSent);

    /* 主窗口仅展示流程服务输出的电压和简短状态，不参与状态迁移。 */
    connect(m_testWorkflow, &RelayTestWorkflowService::measuredVoltageChanged,
            this, [this](int slot, double voltageV) {
        setStatusField("voltageText", tr("工位%1电压 %2 V")
                                 .arg(slot + 1).arg(voltageV, 0, 'f', 3));
    });
    connect(m_testWorkflow, &RelayTestWorkflowService::statusChanged,
            this, [this](const QString &message) {
        showStatusMessage(message, 5000);
    });
    connect(m_testWorkflow, &RelayTestWorkflowService::logGenerated,
            this, [this](const QString &category, const QString &message) {
        appendConnectionLog(category, message);
    });
    connect(m_testWorkflow, &RelayTestWorkflowService::errorOccurred,
            this, [this](const QString &message) {
        Logger::error("RelayTestWorkflow", message);
    });

    /* 保存系统设置后，由流程服务转交电源服务重新加载串口参数。 */
    connect(m_settingsView, &SettingsView::settingsChanged,
            m_testWorkflow, &RelayTestWorkflowService::reloadPowerSupplySettings);

    /* MCU接受任务后，流程服务通知工作台进入运行状态。 */
    connect(m_testWorkflow, &RelayTestWorkflowService::testStarted,
            this, [this](int slot,
                         quint32 taskId,
                         quint8 testMode,
                         const QString &calibTaskId,
                         const QString &subTaskId) {
        Q_UNUSED(testMode);
        m_taskExec->onTestStarted(slot, taskId, calibTaskId, subTaskId);
        const RelayTestProfile &profile = m_taskExec->profileForSlot(slot);
        setStatusField("sessionText", QStringLiteral("任务 #%1").arg(taskId));
        setStatusField("modelText", QStringLiteral("型号 %1")
                               .arg(profile.templateCode.isEmpty()
                                        ? QStringLiteral("—")
                                        : profile.templateCode));
        setStatusField("lotText", QStringLiteral("批次 %1").arg(calibTaskId.left(8)));
        setStatusField("roundText", QStringLiteral("轮次 0/%1")
                               .arg(profile.caseRule.cycleCount));
    });
    /* 任一启动阶段失败时，工作台统一恢复卡片选择和操作状态。 */
    connect(m_testWorkflow, &RelayTestWorkflowService::testStartFailed,
            this, [this](int slot, const QString &reason) {
        appendConnectionLog(
            QStringLiteral("工位%1任务失败").arg(slot + 1),
            QStringLiteral("启动链已终止：%1").arg(reason));
        Logger::error(
            "RelayTestWorkflow",
            QStringLiteral("工位%1启动失败：%2").arg(slot + 1).arg(reason));
        showStatusMessage(
            QStringLiteral("工位%1启动失败：%2").arg(slot + 1).arg(reason),
            10000);
        m_taskExec->onTestStartFailed(slot, reason);
        /* 启动失败的子任务仍有固定报告号，立即刷新报告列表供追溯。 */
        m_history->reload();
    });
    connect(m_testWorkflow, &RelayTestWorkflowService::stateChanged,
            this, [this](int slot,
                         quint8 state,
                         quint8 stepOrder,
                         quint16 cycleIndex,
                         quint16 progressPermille) {
        m_taskExec->onStateChanged(slot, state, stepOrder,
                                   cycleIndex, progressPermille);
        setStatusField("roundText", QStringLiteral("轮次 %1 · %2%")
                               .arg(cycleIndex)
                               .arg(double(progressPermille) / 10.0, 0, 'f', 1));
    });
    connect(m_testWorkflow, &RelayTestWorkflowService::testFinished,
            m_taskExec, [this](int slot,
                               bool passed,
                               int completedCycles,
                               quint16 failMetricMask) {
        m_taskExec->onTestFinished(slot, passed, completedCycles, failMetricMask);
        m_history->reload();
        setStatusField("roundText", QStringLiteral("轮次 %1 · 完成")
                               .arg(completedCycles));
    });
    connect(m_testWorkflow, &RelayTestWorkflowService::powerAppliedRequired,
            this, [this](int slot,
                         quint32 taskId,
                         quint32 requestId,
                         qint32 targetVoltageMv,
                         quint32 timeoutMs) {
        Q_UNUSED(timeoutMs);
        appendConnectionLog(
            QStringLiteral("电源握手"),
            QStringLiteral("工位#%1 任务%2 请求%3 目标%4 mV")
                .arg(slot + 1)
                .arg(taskId)
                .arg(requestId)
                .arg(targetVoltageMv));
    });
    connect(m_testWorkflow, &RelayTestWorkflowService::faultEventOccurred,
            this, [this](int, quint32, quint16, const QString &message) {
        appendConnectionLog(QStringLiteral("试验故障"), message);
        showStatusMessage(message, 5000);
    });

    // 设备连接状态同时转发给任务执行视图，控制「开始执行」按钮使能
    connect(m_connection, &DeviceConnectionService::connectionStateChanged,
            m_taskExec, &TaskExecuteView::onConnectionStateChanged);

    // 型号、指标或案例关联修改后，工作台重新读取数据库目录和配置快照。
    connect(m_templateSvc, &TemplateService::templatesChanged,
            m_taskExec, &TaskExecuteView::reloadCatalog);
    connect(m_testCaseSvc, &TestCaseService::testCasesChanged,
            m_taskExec, &TaskExecuteView::reloadCatalog);
}

/**
 * @brief 切换中央堆叠视图的当前页面。
 * @param index 目标视图索引（0=任务执行 … 4=系统设置）
 *
 * 非 admin 访问系统设置时强制回落到任务执行页并提示；
 * 切到系统设置时调用 reload() 避免显示旧值。
 */
void MainWindow::switchView(int index)
{
    if (!rootObject() || index < 0 || index > 5)
        return;
    if (index == 4 && !canOpenSystemSettings()) {
        showStatusMessage(tr("当前账号无权访问系统设置。"), 3000);
        index = 0;
    }

    rootObject()->setProperty("currentPage", index);
    rootObject()->setProperty("homeOpen", false);
    if (index == 1 && m_history) m_history->reload();
    // 切换到系统设置时重新从 INI 加载，避免显示旧值
    if (index == 4) m_settingsView->reload();
}

/**
 * @brief 设备连接状态变化：记录链路日志并在状态栏提示。
 * @param slot 设备槽位(0..N-1，-1表示未定位)
 * @param connected true 已连接，false 已断开
 */
void MainWindow::onConnectionStateChanged(int slot, bool connected)
{
    const QString who = slot >= 0
        ? QStringLiteral("CLIENT#%1").arg(slot + 1)
        : QStringLiteral("CLIENT");
    appendConnectionLog(who,
                        connected
                            ? QStringLiteral("客户端已连接")
                            : QStringLiteral("客户端已断开，服务端继续等待自动重连"));
    if (slot >= 0) {
        showStatusMessage(connected
            ? tr("TCP客户端 #%1 已连接").arg(slot + 1)
            : tr("客户端 #%1 已断开，服务端继续等待重连").arg(slot + 1), 3000);
    }
}

/**
 * @brief 处理网络错误：写日志、记链路日志并在状态栏提示 5 秒。
 * @param slot 设备槽位(未定位时为-1)
 * @param msg 错误描述文本
 */
void MainWindow::onErrorOccurred(int slot, const QString &msg)
{
    Logger::error("MainWindow", msg);
    const QString who = slot >= 0
        ? QStringLiteral("ERROR#%1").arg(slot + 1)
        : QStringLiteral("ERROR");
    appendConnectionLog(who, msg);
    showStatusMessage("错误: " + msg, 5000);
}
