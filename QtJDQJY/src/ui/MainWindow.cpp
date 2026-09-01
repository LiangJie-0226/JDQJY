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
#include "util/ThemeManager.h"
#include "util/WindowChrome.h"
#include "protocol/BacpProtocolFormatter.h"

#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QFrame>
#include <QStatusBar>
#include <QMessageBox>
#include <QCloseEvent>
#include <QTimer>
#include <QDateTime>
#include <QPainter>
#include <QLinearGradient>
#include <QWidget>
#include <QButtonGroup>
#include <QAbstractButton>
#include <QScreen>
#include <QGuiApplication>
#include <QFile>
#include <QMenu>
#include <QWidgetAction>
#include <QDialog>
#include <QPlainTextEdit>
#include <QFontDatabase>
#include <QComboBox>
#include <QLineEdit>
#include <QTableWidget>
#include <QHeaderView>
#include <QTabWidget>
#include <QAbstractItemView>
#include <QBrush>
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
QIcon makeNavIcon(const QString &path, const QSize &size = QSize(18, 18))
{
    auto loadWithColor = [&](const QColor &color) -> QPixmap {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) return QPixmap();
        QByteArray data = f.readAll();
        const QByteArray hex = color.name(QColor::HexRgb).toUtf8();
        data.replace("#8ea6c7", hex);
        data.replace("#7fb8d8", hex);
        QPixmap pixmap;
        if (!pixmap.loadFromData(data, "SVG")) return QPixmap();
        return pixmap.scaled(size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    };
    QIcon icon;
    icon.addPixmap(loadWithColor(QColor("#7fb8d8")), QIcon::Normal, QIcon::Off);
    icon.addPixmap(loadWithColor(QColor("#45d7ff")), QIcon::Normal, QIcon::On);
    icon.addPixmap(loadWithColor(QColor("#b8f4ff")), QIcon::Active, QIcon::Off);
    icon.addPixmap(loadWithColor(QColor("#58e1ff")), QIcon::Active, QIcon::On);
    return icon;
}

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
QIcon makeUserAvatarIcon(const QString &name)
{
    QPixmap pixmap(24, 24);
    pixmap.fill(Qt::transparent);

    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor("#45d7ff"));
    p.drawEllipse(QRectF(0.5, 0.5, 23, 23));

    QFont font = p.font();
    font.setBold(true);
    font.setPointSize(9);
    p.setFont(font);
    p.setPen(QColor("#062033"));

    const QString trimmed = name.trimmed();
    const QString letter = trimmed.isEmpty()
        ? QStringLiteral("?")
        : trimmed.left(1).toUpper();
    p.drawText(pixmap.rect(), Qt::AlignCenter, letter);
    return QIcon(pixmap);
}

/** @brief 顶栏品牌图标：32×32 圆角方块，青色渐变底 + "R" 字母（自绘）。 */
class BrandMark : public QWidget {
public:
    explicit BrandMark(QWidget *parent = nullptr) : QWidget(parent) { setFixedSize(32, 32); }
protected:
    /** @brief 绘制渐变圆角底、描边与居中 "R" 字母。 */
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        // 青色渐变背景（UIv3 --accent rgba(69,215,255)）
        QLinearGradient g(0, 0, 32, 32);
        g.setColorAt(0, QColor(69, 215, 255, 51));   // rgba(69,215,255,0.20)
        g.setColorAt(1, QColor(30, 166, 255, 15));   // rgba(30,166,255,0.06)
        p.setPen(QPen(QColor(69, 215, 255, 66), 1)); // rgba(69,215,255,0.26)
        p.setBrush(g);
        p.drawRoundedRect(QRectF(0.5, 0.5, 31, 31), 10, 10);
        // R 字母
        p.setPen(QColor("#45d7ff"));
        QFont f = p.font();
        f.setPointSize(11);
        f.setBold(true);
        p.setFont(f);
        p.drawText(rect(), Qt::AlignCenter, "R");
    }
};
}

/**
 * @brief 构造函数：装配服务与 UI、启动 TCP 服务端并自适应屏幕尺寸。
 * @param parent 父窗口指针
 */
MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setupServices();
    setupTopBar();
    setupViews();
    setupCommunicationLog();
    setupStatusBar();
    setupConnections();

    ThemeManager::instance()->loadDefaultTheme();
    setWindowTitle(tr("继电器智能校验装置"));

    // 10.1寸屏幕适配：根据可用屏幕尺寸自动调整窗口大小
    // Windows 缩放（DPI）已在 main() 中通过 HighDpiScaleFactorRoundingPolicy 处理
    if (const QScreen *screen = QGuiApplication::primaryScreen()) {
        const QRect avail = screen->availableGeometry(); // 排除任务栏
        const int w = avail.width();
        const int h = avail.height();

        // 最小窗口限制：保证导航、表格、图表等核心 UI 不被压扁
        setMinimumSize(860, 540);

        if (w <= 1280 || h <= 800) {
            // 小屏（10.1寸 1280×800 及更低）：直接最大化，充分利用屏幕且不留白边
            showMaximized();
        } else if (w <= 1440 || h <= 900) {
            // 中屏：窗口 1200×750，居中
            int winW = qMin(1200, w - 40);
            int winH = qMin(750,  h - 40);
            resize(winW, winH);
            move(avail.center() - QRect(0, 0, winW, winH).center());
        } else {
            // 大屏：1280×800，居中
            resize(1280, 800);
            move(avail.center() - QRect(0, 0, 1280, 800).center());
        }
    } else {
        setMinimumSize(860, 540);
        resize(1024, 640); // fallback
    }

    // 默认显示「任务执行」页面（索引 0）
    switchView(0);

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
            statusBar()->showMessage(QStringLiteral("TCP服务端已监听 %1，等待客户端连接").arg(addr), 5000);
        } else {
            Logger::error("MainWindow", QStringLiteral("TCP服务端监听0.0.0.0:%1失败").arg(listenPort));
            appendConnectionLog(QStringLiteral("ERROR"),
                                QStringLiteral("监听 0.0.0.0:%1 失败，请检查端口占用").arg(listenPort));
            statusBar()->showMessage(QStringLiteral("TCP %1端口监听失败，请检查端口占用").arg(listenPort), 5000);
        }
    }

    // 启动 1 秒定时器，刷新状态栏时钟显示
    auto *clock = new QTimer(this);
    connect(clock, &QTimer::timeout, this, [this]() {
        m_sbTime->setText("时间 " + QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss"));
    });
    clock->start(1000);
}

MainWindow::~MainWindow() = default;

/**
 * @brief 窗口首次显示时应用深色标题栏。
 * @param e 显示事件
 */
void MainWindow::showEvent(QShowEvent *e)
{
    QMainWindow::showEvent(e);
    WindowChrome::applyDarkTitleBar(this);
}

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

    /* 底层命令与8台卡槽独立电源由流程服务编排，主窗口不保存中间状态。 */
    auto *relayTestCommand = new RelayTestCommandService(m_connection, this);
    QList<PowerSupplyService *> powerSupplies;
    powerSupplies.reserve(8);
    for (int slot = 0; slot < 8; ++slot)
        powerSupplies.append(new PowerSupplyService(slot, this));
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
    m_topBar = new QWidget(this);
    m_topBar->setObjectName("TopBar");
    m_topBar->setFixedHeight(56);

    auto *h = new QHBoxLayout(m_topBar);
    // 高DPI屏幕的逻辑宽度可能只有约853px，缩小外围间距可为5个导航入口保留空间。
    h->setContentsMargins(12, 0, 12, 0);
    h->setSpacing(8);

    // 品牌区：logo-dot + 单行标题
    auto *mark = new BrandMark(m_topBar);
    h->addWidget(mark, 0, Qt::AlignVCenter);

    auto *brandTitle = new QLabel("继电器智能校验装置", m_topBar);
    brandTitle->setObjectName("BrandTitle");
    h->addWidget(brandTitle, 0, Qt::AlignVCenter);

    h->addSpacing(12);

    // 中央标签菜单（带 SVG 图标，互斥）
    auto makeTab = [this](const QString &iconPath, const QString &text) {
        auto *b = new QPushButton(text, m_topBar);
        b->setObjectName("NavTab");
        b->setCheckable(true);
        b->setCursor(Qt::PointingHandCursor);
        b->setFlat(true);
        b->setFixedHeight(40);
        // 禁止布局把末尾导航项压缩到0宽，确保“系统设置”始终可见。
        b->setMinimumWidth(80);
        b->setIcon(makeNavIcon(iconPath));
        b->setIconSize(QSize(18, 18));
        return b;
    };
    m_navTask     = makeTab(":/icons/tab-task.svg",     "实验工作台");
    m_navReport   = makeTab(":/icons/tab-report.svg",   "校验报告");
    m_navTemplate = makeTab(":/icons/tab-relay.svg",    "型号管理");
    m_navTestCase = makeTab(":/icons/tab-testcase.svg", "测试案例");
    m_navSettings = makeTab(":/icons/tab-system.svg",   "系统设置");
    m_navSettings->setVisible(canOpenSystemSettings());
    m_navTask->setChecked(true);

    // 互斥按钮组（点击其他自动取消选中）
    auto *navGroup = new QButtonGroup(this);
    navGroup->setExclusive(true);
    navGroup->addButton(m_navTask,     0);
    navGroup->addButton(m_navReport,   1);
    navGroup->addButton(m_navTemplate, 2);
    navGroup->addButton(m_navTestCase, 3);
    navGroup->addButton(m_navSettings, 4);

    auto *menu = new QHBoxLayout();
    menu->setSpacing(6);
    menu->addWidget(m_navTask);
    menu->addWidget(m_navReport);
    menu->addWidget(m_navTemplate);
    menu->addWidget(m_navTestCase);
    menu->addWidget(m_navSettings);
    h->addLayout(menu);

    h->addStretch(1);

    // 右侧用户下拉菜单
    const auto refreshUserButton = [this]() {
        const User &user = AuthService::instance()->currentUser();
        const QString name = userMenuName(user);
        m_userMenuButton->setText(name + QStringLiteral(" ▾"));
        m_userMenuButton->setIcon(makeUserAvatarIcon(name));
    };

    m_userMenuButton = new QPushButton(m_topBar);
    m_userMenuButton->setObjectName("UserMenuButton");
    m_userMenuButton->setCursor(Qt::PointingHandCursor);
    m_userMenuButton->setFlat(true);
    m_userMenuButton->setFixedHeight(34);
    // 适度压缩用户区宽度，为高DPI小屏导航栏留出空间。
    m_userMenuButton->setMinimumWidth(110);
    m_userMenuButton->setIconSize(QSize(24, 24));
    refreshUserButton();
    h->addWidget(m_userMenuButton, 0, Qt::AlignVCenter);

    connect(m_userMenuButton, &QPushButton::clicked, this, [this, refreshUserButton]() {
        const User &user = AuthService::instance()->currentUser();

        QMenu menu(this);
        menu.setObjectName("UserMenu");
        constexpr int userMenuWidth = 164;
        menu.setFixedWidth(userMenuWidth);

        auto *header = new QWidget(&menu);
        header->setObjectName("UserMenuHeader");
        header->setFixedWidth(userMenuWidth);
        auto *headerLayout = new QVBoxLayout(header);
        headerLayout->setContentsMargins(14, 11, 14, 9);
        headerLayout->setSpacing(3);

        auto *nameLabel = new QLabel(userMenuName(user), header);
        nameLabel->setObjectName("UserMenuName");
        auto *roleLabel = new QLabel(userMenuRole(user), header);
        roleLabel->setObjectName("UserMenuRole");
        headerLayout->addWidget(nameLabel);
        headerLayout->addWidget(roleLabel);

        auto *headerAction = new QWidgetAction(&menu);
        headerAction->setDefaultWidget(header);
        menu.addAction(headerAction);
        menu.addSeparator();

        bool logoutRequested = false;
        auto *logoutButton = new QPushButton(QStringLiteral("退出登录"), &menu);
        logoutButton->setObjectName("UserMenuLogout");
        logoutButton->setCursor(Qt::PointingHandCursor);
        logoutButton->setFlat(true);
        logoutButton->setFixedSize(userMenuWidth, 42);
        logoutButton->setIcon(QIcon(QStringLiteral(":/icons/logout.svg")));
        logoutButton->setIconSize(QSize(18, 18));

        auto *logoutAction = new QWidgetAction(&menu);
        logoutAction->setDefaultWidget(logoutButton);
        menu.addAction(logoutAction);

        connect(logoutButton, &QPushButton::clicked, &menu, [&menu, &logoutRequested]() {
            logoutRequested = true;
            menu.close();
        });

        const int menuX = m_userMenuButton->width() - userMenuWidth;
        const QPoint menuPos = m_userMenuButton->mapToGlobal(
            QPoint(menuX, m_userMenuButton->height() + 8));
        menu.exec(menuPos);
        if (!logoutRequested)
            return;

        if (QMessageBox::question(this, tr("退出登录"), tr("确定要退出当前登录吗？"))
            != QMessageBox::Yes) {
            return;
        }

        AuthService::instance()->logout();
        hide();

        LoginDialog loginDlg(this);
        if (loginDlg.exec() == QDialog::Accepted) {
            refreshUserButton();
            m_navSettings->setVisible(canOpenSystemSettings());
            if (!canOpenSystemSettings() && m_stack->currentIndex() == 4)
                switchView(0);
            show();
            WindowChrome::applyDarkTitleBar(this);
        } else {
            close();
        }
    });

    // 导航按钮点击 → 切换堆叠视图
    connect(navGroup, QOverload<QAbstractButton *, bool>::of(&QButtonGroup::buttonToggled),
            this, [this, navGroup](QAbstractButton *btn, bool checked) {
        if (checked) switchView(navGroup->id(btn));
    });
}

/**
 * @brief 创建五个功能子视图并装入中央 QStackedWidget。
 *
 * 索引约定：0=任务执行 1=校验报告 2=型号管理 3=测试案例 4=系统设置。
 */
void MainWindow::setupViews()
{
    // 创建五个功能子视图，注入所需服务
    m_taskExec     = new TaskExecuteView(m_profileSvc, m_metricSvc, this);
    m_history      = new HistoryView(m_historySvc, m_reportSvc,
                                     m_profileSvc, m_metricSvc, this);
    m_templateView = new TemplateView(m_templateSvc, this);
    m_testCaseView = new TestCaseView(m_testCaseSvc, this);
    m_settingsView = new SettingsView(this);

    // 加入堆叠容器，索引与 switchView() 约定一致：
    // 0=任务执行  1=校验报告  2=型号管理  3=测试案例  4=系统设置
    m_stack = new QStackedWidget(this);
    m_stack->addWidget(m_taskExec);       // 0 — 任务执行
    m_stack->addWidget(m_history);        // 1 — 校验报告
    m_stack->addWidget(m_templateView);   // 2 — 型号管理
    m_stack->addWidget(m_testCaseView);   // 3 — 测试案例
    m_stack->addWidget(m_settingsView);   // 4 — 系统设置

    // 整体布局：顶栏 + 堆叠视图
    auto *central = new QWidget(this);
    auto *cl = new QVBoxLayout(central);
    cl->setContentsMargins(0, 0, 0, 0);
    cl->setSpacing(0);
    cl->addWidget(m_topBar);
    cl->addWidget(m_stack, 1);
    setCentralWidget(central);
}

/**
 * @brief 构建底部状态栏。
 *
 * 依次排布会话、型号、批次、电压、轮次标签，时间标签固定在右侧，
 * 由 1 秒定时器刷新。
 */
void MainWindow::setupStatusBar()
{
    auto *sb = statusBar();
    // 状态栏标签工厂：统一使用 Tech Dark 风格的次要高亮字体
    auto makeSb = [this](const QString &text) {
        auto *l = new QLabel(text, this);
        l->setStyleSheet("color:#8ea6c7; font-family:'JetBrains Mono'; font-size:10px;");
        return l;
    };
    m_sbSession = makeSb("Session #—");
    m_sbModel   = makeSb("型号 —");
    m_sbLot     = makeSb("批次 —");
    m_sbVoltage = makeSb("当前电压 —");
    m_sbRound   = makeSb("轮次 —");
    m_sbTime    = makeSb("时间 " + QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss"));
    sb->addWidget(m_sbSession);
    sb->addWidget(m_sbModel);
    sb->addWidget(m_sbLot);
    sb->addWidget(m_sbVoltage);
    sb->addWidget(m_sbRound);
    // 时间标签固定在状态栏最右侧
    sb->addPermanentWidget(m_sbTime);
}

/** @brief 创建不占用主界面布局的TCP通信日志与协议调试悬浮窗口。 */
void MainWindow::setupCommunicationLog()
{
    /*
     * 使用非模态Qt::Tool窗口，不调用addDockWidget，也不加入中央布局。
     * 因此日志弹窗的显示、移动和关闭都不会压缩实验工作台页面。
     */
    m_communicationLogDialog = new QDialog(this, Qt::Tool | Qt::WindowCloseButtonHint);
    m_communicationLogDialog->setObjectName(QStringLiteral("CommunicationBinaryLogDialog"));
    m_communicationLogDialog->setWindowTitle(tr("通信日志 · 协议调试"));
    m_communicationLogDialog->setAttribute(Qt::WA_QuitOnClose, false);
    m_communicationLogDialog->resize(1120, 680);

    QWidget *panel = new QWidget(m_communicationLogDialog);
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(6);

    /* ── 工具行：心跳指示灯 + 按需查看协议说明 + 清空 ── */
    auto *toolbar = new QHBoxLayout();
    toolbar->setSpacing(6);

    m_heartbeatLed = new QLabel(panel);
    m_heartbeatLed->setObjectName(QStringLiteral("HeartbeatLed"));
    m_heartbeatLed->setProperty("hbState", QStringLiteral("lost"));
    m_heartbeatLed->setFixedSize(10, 10);

    m_heartbeatText = new QLabel(tr("心跳未建立"), panel);
    m_heartbeatText->setObjectName(QStringLiteral("HeartbeatText"));

    auto *protocolHelpButton = new QPushButton(tr("协议说明"), panel);
    protocolHelpButton->setFixedWidth(88);
    auto *clearButton = new QPushButton(tr("清空"), panel);
    clearButton->setFixedWidth(72);

    toolbar->addWidget(m_heartbeatLed);
    toolbar->addWidget(m_heartbeatText);
    toolbar->addStretch();
    toolbar->addWidget(protocolHelpButton);
    toolbar->addWidget(clearButton);
    layout->addLayout(toolbar);

    /* ── 页签1：报文摘要、字段详情和原始HEX ── */
    m_communicationTabs = new QTabWidget(panel);
    auto *protocolPage = new QWidget(m_communicationTabs);
    auto *protocolLayout = new QVBoxLayout(protocolPage);
    protocolLayout->setContentsMargins(4, 4, 4, 4);
    protocolLayout->setSpacing(6);

    m_protocolFrameTable = new QTableWidget(0, 8, protocolPage);
    m_protocolFrameTable->setHorizontalHeaderLabels(
        {tr("时间"), tr("方向"), tr("工位"), tr("命令"),
         tr("模式"), tr("结果"), tr("CRC"), tr("长度")});
    m_protocolFrameTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_protocolFrameTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_protocolFrameTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_protocolFrameTable->setAlternatingRowColors(true);
    m_protocolFrameTable->verticalHeader()->setVisible(false);
    m_protocolFrameTable->horizontalHeader()->setStretchLastSection(false);
    m_protocolFrameTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_protocolFrameTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    protocolLayout->addWidget(m_protocolFrameTable, 3);

    auto *detailTitle = new QLabel(tr("字段详情（选择上方报文查看）"), protocolPage);
    detailTitle->setStyleSheet(QStringLiteral("color:#8ea6c7;"));
    protocolLayout->addWidget(detailTitle);

    m_protocolFieldTable = new QTableWidget(0, 4, protocolPage);
    m_protocolFieldTable->setHorizontalHeaderLabels(
        {tr("偏移"), tr("原始字节"), tr("字段"), tr("解析值")});
    m_protocolFieldTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_protocolFieldTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_protocolFieldTable->verticalHeader()->setVisible(false);
    m_protocolFieldTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_protocolFieldTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_protocolFieldTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_protocolFieldTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    protocolLayout->addWidget(m_protocolFieldTable, 4);

    auto *rawTitle = new QLabel(tr("原始HEX（可选择并复制）"), protocolPage);
    rawTitle->setStyleSheet(QStringLiteral("color:#8ea6c7;"));
    protocolLayout->addWidget(rawTitle);
    m_protocolRawHexEdit = new QPlainTextEdit(protocolPage);
    m_protocolRawHexEdit->setReadOnly(true);
    m_protocolRawHexEdit->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    m_protocolRawHexEdit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_protocolRawHexEdit->setMaximumHeight(72);
    protocolLayout->addWidget(m_protocolRawHexEdit);

    /* ── 页签2：监听、连接、断开和错误等非协议日志 ── */
    auto *connectionPage = new QWidget(m_communicationTabs);
    auto *connectionLayout = new QVBoxLayout(connectionPage);
    connectionLayout->setContentsMargins(4, 4, 4, 4);
    m_connectionLogEdit = new QPlainTextEdit(connectionPage);
    m_connectionLogEdit->setReadOnly(true);
    m_connectionLogEdit->setMaximumBlockCount(1000);
    m_connectionLogEdit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_connectionLogEdit->setPlaceholderText(tr("等待服务端监听和嵌入式客户端连接……"));
    connectionLayout->addWidget(m_connectionLogEdit);

    m_communicationTabs->addTab(protocolPage, tr("协议报文"));
    m_communicationTabs->addTab(connectionPage, tr("连接日志"));
    layout->addWidget(m_communicationTabs, 1);

    /* ── 协议调试行：槽位 + HEX输入 + 发送 + 快捷指令 ── */
    auto *debugRow = new QHBoxLayout();
    debugRow->setSpacing(6);

    auto *slotLabel = new QLabel(tr("工位:"), panel);
    m_debugSlotCombo = new QComboBox(panel);
    for (int i = 0; i < 8; ++i)
        m_debugSlotCombo->addItem(QStringLiteral("工位#%1").arg(i + 1), i);
    m_debugSlotCombo->setFixedWidth(90);

    m_debugHexInput = new QLineEdit(panel);
    m_debugHexInput->setObjectName(QStringLiteral("DebugHexInput"));
    m_debugHexInput->setPlaceholderText(
        tr("HEX: BA 01 10 00 00 FF 01 00 01 00 00 00 00 00 00 00 00 00 00 00"));
    m_debugHexInput->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));

    auto *sendButton = new QPushButton(tr("发送"), panel);
    sendButton->setObjectName(QStringLiteral("DebugSendButton"));
    sendButton->setFixedWidth(64);

    debugRow->addWidget(slotLabel);
    debugRow->addWidget(m_debugSlotCombo);
    debugRow->addWidget(m_debugHexInput, 1);
    debugRow->addWidget(sendButton);
    layout->addLayout(debugRow);

    /* ── 心跳定时器 ── */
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

    /* ── 按钮信号 ── */
    connect(clearButton, &QPushButton::clicked, this, [this]() {
        m_protocolFrameTable->setRowCount(0);
        m_protocolFieldTable->setRowCount(0);
        m_protocolRawHexEdit->clear();
        m_connectionLogEdit->clear();
    });
    connect(protocolHelpButton, &QPushButton::clicked, this, [this]() {
        QMessageBox::information(
            m_communicationLogDialog,
            tr("BACP V1 协议说明"),
            tr("通用帧结构（多字节字段为小端序）：\n\n"
               "BA同步字 | 版本 | 命令 | 从机ID(2B) | 通道 | 标志 | 序号 | "
               "参数(8B) | 载荷长度(2B) | 载荷 | CRC16/MODBUS(2B)\n\n"
               "标志 bit0：要求应答；bit1：当前为应答帧。\n"
               "命令 0x10/0x11：心跳请求/应答。\n"
               "命令 0x22/0xA2：开始试验请求/应答。\n"
               "测试模式 1：步进升降压；2：24V额定综合；3：24V老化。"));
    });
    connect(sendButton, &QPushButton::clicked,
            this, &MainWindow::onDebugSendClicked);
    connect(m_debugHexInput, &QLineEdit::returnPressed,
            this, &MainWindow::onDebugSendClicked);
    connect(m_protocolFrameTable, &QTableWidget::currentCellChanged,
            this, [this](int currentRow, int, int, int) {
        m_protocolFieldTable->setRowCount(0);
        m_protocolRawHexEdit->clear();
        if (currentRow < 0 || m_protocolFrameTable->item(currentRow, 0) == nullptr)
            return;
        const QByteArray rawFrame = m_protocolFrameTable->item(currentRow, 0)
                                        ->data(Qt::UserRole).toByteArray();
        const QList<BacpProtocolFrameInfo> frames = BacpProtocolFormatter::inspect(rawFrame);
        if (frames.isEmpty())
            return;
        const BacpProtocolFrameInfo &frame = frames.first();
        for (const BacpProtocolFieldInfo &field : frame.fields) {
            const int row = m_protocolFieldTable->rowCount();
            m_protocolFieldTable->insertRow(row);
            m_protocolFieldTable->setItem(row, 0, new QTableWidgetItem(field.offset));
            m_protocolFieldTable->setItem(row, 1, new QTableWidgetItem(field.rawBytes));
            m_protocolFieldTable->setItem(row, 2, new QTableWidgetItem(field.fieldName));
            m_protocolFieldTable->setItem(row, 3, new QTableWidgetItem(field.parsedValue));
        }
        m_protocolRawHexEdit->setPlainText(
            QString::fromLatin1(frame.rawFrame.toHex(' ').toUpper()));
    });

    auto *dialogLayout = new QVBoxLayout(m_communicationLogDialog);
    dialogLayout->setContentsMargins(0, 0, 0, 0);
    dialogLayout->addWidget(panel);

    /* 主窗口进入事件循环后再显示，保证弹窗定位不受主窗口构造阶段尺寸变化影响。 */
    QTimer::singleShot(0, this, [this]() {
        if (m_communicationLogDialog == nullptr)
            return;
        const QPoint popupPosition = frameGeometry().topLeft() + QPoint(40, 80);
        m_communicationLogDialog->move(popupPosition);
        m_communicationLogDialog->show();
        m_communicationLogDialog->raise();
    });
}

/** @brief 将指定工位的通信方向、BACP字段说明和HEX原文写入悬浮日志窗。 */
void MainWindow::appendCommunicationLog(int slot,
                                        bool sentByServer,
                                        const QByteArray &data)
{
    if (m_protocolFrameTable == nullptr || data.isEmpty())
        return;

    const QString workstation = slot >= 0
        ? QStringLiteral("工位#%1").arg(slot + 1)
        : QStringLiteral("未识别工位");
    const QString direction = sentByServer ? QStringLiteral("QT->MCU")
                                           : QStringLiteral("MCU->QT");
    const QList<BacpProtocolFrameInfo> frames = BacpProtocolFormatter::inspect(data);
    for (const BacpProtocolFrameInfo &frame : frames) {
        const int row = m_protocolFrameTable->rowCount();
        m_protocolFrameTable->insertRow(row);

        auto *timeItem = new QTableWidgetItem(
            QDateTime::currentDateTime().toString("hh:mm:ss.zzz"));
        timeItem->setData(Qt::UserRole, frame.rawFrame);
        m_protocolFrameTable->setItem(row, 0, timeItem);
        m_protocolFrameTable->setItem(row, 1, new QTableWidgetItem(direction));
        m_protocolFrameTable->setItem(row, 2, new QTableWidgetItem(workstation));
        m_protocolFrameTable->setItem(row, 3, new QTableWidgetItem(frame.commandName));
        m_protocolFrameTable->setItem(row, 4, new QTableWidgetItem(frame.testMode));
        m_protocolFrameTable->setItem(row, 5, new QTableWidgetItem(frame.result));
        auto *crcItem = new QTableWidgetItem(frame.crcStatus);
        crcItem->setForeground(QBrush(frame.crcStatus == QStringLiteral("正常")
                                         ? QColor(QStringLiteral("#42d392"))
                                         : QColor(QStringLiteral("#ff647c"))));
        m_protocolFrameTable->setItem(row, 6, crcItem);
        m_protocolFrameTable->setItem(
            row, 7, new QTableWidgetItem(QStringLiteral("%1 B").arg(frame.rawFrame.size())));

        const QColor directionColor = sentByServer
            ? QColor(QStringLiteral("#59b8ff"))
            : QColor(QStringLiteral("#42d392"));
        m_protocolFrameTable->item(row, 1)->setForeground(QBrush(directionColor));
    }

    /* 自动选中最新报文，使下方详情立即跟随；用户仍可点击历史行回看。 */
    if (m_protocolFrameTable->rowCount() > 0) {
        const int latestRow = m_protocolFrameTable->rowCount() - 1;
        m_protocolFrameTable->selectRow(latestRow);
        m_protocolFrameTable->scrollToBottom();
    }
}

/** @brief 向悬浮窗口追加一条不含协议数据的TCP连接状态日志。 */
void MainWindow::appendConnectionLog(const QString &category,
                                     const QString &message)
{
    if (m_connectionLogEdit == nullptr || message.isEmpty())
        return;

    m_connectionLogEdit->appendPlainText(
        QStringLiteral("[%1] %2 | %3")
            .arg(QDateTime::currentDateTime().toString("hh:mm:ss.zzz"),
                 category,
                 message));
}

/** @brief 显示嵌入式到Qt方向的原始字节，按槽位区分设备，并刷新心跳指示灯。 */
void MainWindow::onRawDataReceived(int slot, const QByteArray &data)
{
    /* 纯 BACP 心跳帧只更新 LED 指示灯，不写入日志（避免高频刷屏）。 */
    if (!BacpHeartbeatCodec::looksLikeHeartbeat(data))
        appendCommunicationLog(slot, false, data);

    /* 收到任何下行数据即视为链路活跃：绿灯闪烁并重启超时检测。 */
    if (!data.isEmpty()) {
        m_heartbeatLed->setProperty("hbState", QStringLiteral("active"));
        m_heartbeatLed->style()->unpolish(m_heartbeatLed);
        m_heartbeatLed->style()->polish(m_heartbeatLed);
        m_heartbeatText->setText(tr("心跳正常"));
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
    m_heartbeatLed->setProperty("hbState", QStringLiteral("lost"));
    m_heartbeatLed->style()->unpolish(m_heartbeatLed);
    m_heartbeatLed->style()->polish(m_heartbeatLed);
    m_heartbeatText->setText(tr("心跳超时"));
}

/** @brief 心跳闪烁结束：指示灯从亮绿降为稳绿。 */
void MainWindow::onHeartbeatFlashEnd()
{
    m_heartbeatLed->setProperty("hbState", QStringLiteral("idle"));
    m_heartbeatLed->style()->unpolish(m_heartbeatLed);
    m_heartbeatLed->style()->polish(m_heartbeatLed);
}

/** @brief 解析HEX输入并向目标槽位发送原始BACP帧。 */
void MainWindow::onDebugSendClicked()
{
    const QString hexText = m_debugHexInput->text().trimmed();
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

    const int slot = m_debugSlotCombo->currentData().toInt();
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
        m_sbVoltage->setText(tr("工位%1电压 %2 V")
                                 .arg(slot + 1).arg(voltageV, 0, 'f', 3));
    });
    connect(m_testWorkflow, &RelayTestWorkflowService::statusChanged,
            this, [this](const QString &message) {
        statusBar()->showMessage(message, 5000);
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
        m_sbSession->setText(QStringLiteral("任务 #%1").arg(taskId));
        m_sbModel->setText(QStringLiteral("型号 %1")
                               .arg(profile.templateCode.isEmpty()
                                        ? QStringLiteral("—")
                                        : profile.templateCode));
        m_sbLot->setText(QStringLiteral("批次 %1").arg(calibTaskId.left(8)));
        m_sbRound->setText(QStringLiteral("轮次 0/%1")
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
        statusBar()->showMessage(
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
        m_sbRound->setText(QStringLiteral("轮次 %1 · %2%")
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
        m_sbRound->setText(QStringLiteral("轮次 %1 · 完成")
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
        statusBar()->showMessage(message, 5000);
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
    if (index == 4 && !canOpenSystemSettings()) {
        statusBar()->showMessage(tr("当前账号无权访问系统设置。"), 3000);
        index = 0;
    }

    m_stack->setCurrentIndex(index);
    // 切换到系统设置时重新从 INI 加载，避免显示旧值
    if (index == 4) m_settingsView->reload();
    // 同步五个导航按钮的 checked 状态
    QPushButton *btns[] = { m_navTask, m_navReport, m_navTemplate, m_navTestCase, m_navSettings };
    for (int i = 0; i < 5; ++i) btns[i]->setChecked(i == index);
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
        statusBar()->showMessage(connected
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
    statusBar()->showMessage("错误: " + msg, 5000);
}
