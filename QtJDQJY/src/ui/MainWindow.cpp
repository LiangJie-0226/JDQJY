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
#include "ui/view/CreateTaskDialog.h"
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
#include "service/RelayTestCommandService.h"
#include "util/Logger.h"
#include "util/Settings.h"
#include "util/ThemeManager.h"
#include "util/WindowChrome.h"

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
    if (user.role == QStringLiteral("admin"))
        return QStringLiteral("管理员");
    if (user.role == QStringLiteral("operator"))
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
    return AuthService::instance()->currentUser().role == QStringLiteral("admin");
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
    /* 连接服务只维护TCP；继电器命令服务负责BACP业务帧编码与发送。 */
    m_connection = new DeviceConnectionService(this);
    m_relayTestCommand = new RelayTestCommandService(m_connection, this);
    m_templateSvc = new TemplateService(this);
    m_historySvc = new HistoryService(this);
    m_reportSvc = new ReportService(this);
    m_testCaseSvc = new TestCaseService(this);
    m_profileSvc = new RelayTestProfileService(this);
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
    h->setContentsMargins(20, 0, 20, 0);   // 与 UIv3 page-pad 对齐
    h->setSpacing(16);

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
    m_userMenuButton->setMinimumWidth(126);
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
    m_taskExec     = new TaskExecuteView(m_profileSvc, this);
    m_history      = new HistoryView(m_historySvc, m_reportSvc, this);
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

/** @brief 创建不占用主界面布局的TCP原始二进制悬浮窗口。 */
void MainWindow::setupCommunicationLog()
{
    /*
     * 使用非模态Qt::Tool窗口，不调用addDockWidget，也不加入中央布局。
     * 因此日志弹窗的显示、移动和关闭都不会压缩实验工作台页面。
     */
    m_communicationLogDialog = new QDialog(this, Qt::Tool | Qt::WindowCloseButtonHint);
    m_communicationLogDialog->setObjectName(QStringLiteral("CommunicationBinaryLogDialog"));
    m_communicationLogDialog->setWindowTitle(tr("TCP 二进制日志（临时）"));
    m_communicationLogDialog->setAttribute(Qt::WA_QuitOnClose, false);
    m_communicationLogDialog->resize(900, 260);

    QWidget *panel = new QWidget(m_communicationLogDialog);
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(6);

    auto *toolbar = new QHBoxLayout();
    auto *hint = new QLabel(tr("格式：时间  方向  字节数  十六进制数据"), panel);
    hint->setStyleSheet(QStringLiteral("color:#8ea6c7;"));
    auto *clearButton = new QPushButton(tr("清空"), panel);
    clearButton->setFixedWidth(72);
    toolbar->addWidget(hint);
    toolbar->addStretch();
    toolbar->addWidget(clearButton);
    layout->addLayout(toolbar);

    m_communicationLogEdit = new QPlainTextEdit(panel);
    m_communicationLogEdit->setReadOnly(true);
    m_communicationLogEdit->setMaximumBlockCount(1000);
    m_communicationLogEdit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_communicationLogEdit->setPlaceholderText(
        tr("等待客户端连接并发送数据……"));
    layout->addWidget(m_communicationLogEdit);

    connect(clearButton, &QPushButton::clicked,
            m_communicationLogEdit, &QPlainTextEdit::clear);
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

/** @brief 追加一条经过长度保护的十六进制通信记录。 */
void MainWindow::appendCommunicationLog(const QString &direction,
                                        const QByteArray &data)
{
    if (m_communicationLogEdit == nullptr || data.isEmpty())
        return;

    /* 单次最多展示4096字节，避免异常大包长时间阻塞界面线程。 */
    constexpr qsizetype displayLimit = 4096;
    const QByteArray visibleData = data.left(displayLimit);
    QString line = QStringLiteral("[%1] %2 %3B | %4")
                       .arg(QDateTime::currentDateTime().toString("hh:mm:ss.zzz"),
                            direction)
                       .arg(data.size())
                       .arg(QString::fromLatin1(visibleData.toHex(' ').toUpper()));
    if (data.size() > displayLimit)
        line += QStringLiteral(" ...（其余%1字节省略）").arg(data.size() - displayLimit);
    m_communicationLogEdit->appendPlainText(line);
}

/** @brief 向悬浮窗口追加一条不含协议数据的TCP连接状态日志。 */
void MainWindow::appendConnectionLog(const QString &category,
                                     const QString &message)
{
    if (m_communicationLogEdit == nullptr || message.isEmpty())
        return;

    m_communicationLogEdit->appendPlainText(
        QStringLiteral("[%1] %2 | %3")
            .arg(QDateTime::currentDateTime().toString("hh:mm:ss.zzz"),
                 category,
                 message));
}

/** @brief 显示嵌入式到Qt方向的原始字节，按槽位区分设备。 */
void MainWindow::onRawDataReceived(int slot, const QByteArray &data)
{
    const QString tag = slot >= 0
        ? QStringLiteral("客户端#%1 → 服务端").arg(slot + 1)
        : QStringLiteral("客户端 → 服务端");
    appendCommunicationLog(tag, data);
}

/** @brief 显示Qt到嵌入式方向的原始字节，按槽位区分设备。 */
void MainWindow::onRawDataSent(int slot, const QByteArray &data)
{
    const QString tag = slot >= 0
        ? QStringLiteral("服务端 → 客户端#%1").arg(slot + 1)
        : QStringLiteral("服务端 → 客户端");
    appendCommunicationLog(tag, data);
}

/**
 * @brief 集中连接各控件与业务对象之间的 Qt 信号/槽。
 *
 * 当前阶段只接入 TCP 连接状态与原始数据日志，不发送任何测试业务命令；
 * 型号/案例变更信号转发给工作台以触发目录重载。
 */
void MainWindow::setupConnections()
{
    // 任务执行视图的三大请求信号转接到主窗口槽
    connect(m_taskExec, &TaskExecuteView::createTaskRequested,
            this, &MainWindow::onCreateTaskRequested);
    connect(m_taskExec, &TaskExecuteView::startExecutionRequested,
            this, &MainWindow::onStartExecutionRequested);
    connect(m_taskExec, &TaskExecuteView::exportResultsRequested,
            this, &MainWindow::onExportResultsRequested);

    // 嵌入式TCP客户端连接状态和网络错误 → 主窗口。
    connect(m_connection, &DeviceConnectionService::connectionStateChanged,
            this, &MainWindow::onConnectionStateChanged);
    connect(m_connection, &DeviceConnectionService::errorOccurred,
            this, &MainWindow::onErrorOccurred);
    connect(m_connection, &DeviceConnectionService::rawDataReceived,
            this, &MainWindow::onRawDataReceived);
    connect(m_connection, &DeviceConnectionService::rawDataSent,
            this, &MainWindow::onRawDataSent);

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
 * @brief 响应「创建任务」：弹出 CreateTaskDialog，确认后回写计划并刷新状态栏。
 */
void MainWindow::onCreateTaskRequested()
{
    // 弹出「创建任务」对话框，传入当前计划作为初始值
    CreateTaskDialog dlg(m_taskExec->plan(), this);
    if (dlg.exec() == QDialog::Accepted) {
        TestPlan p = dlg.plan();
        m_taskExec->setPlan(p);
        // 更新状态栏信息
        m_sbModel->setText("型号 " + p.modelName);
        m_sbLot->setText("批次 " + p.lotNumber);
        m_sbRound->setText(QString("轮次 1 / %1").arg(p.rounds));
    }
}

/**
 * @brief 响应「开始执行」：向当前工位下发BACP老化联调开始命令。
 */
void MainWindow::onStartExecutionRequested()
{
    const int slot = m_taskExec->currentSlot();
    if (slot < 0 || !m_connection->isConnected(slot)) {
        statusBar()->showMessage(tr("当前工位未连接，无法开始任务"), 5000);
        return;
    }

    const RelayTestProfile &profile = m_taskExec->currentProfile();
    if (profile.caseRule.mode != RelayCaseRule::Mode::Aging) {
        statusBar()->showMessage(tr("当前阶段只接通老化试验开始命令"), 5000);
        return;
    }

    static quint32 nextTaskId = 1U;
    QString errorText;
    const quint32 taskId = nextTaskId++;
    if (!m_relayTestCommand->startAgingTest(slot, taskId, &errorText)) {
        statusBar()->showMessage(errorText, 5000);
        return;
    }

    m_taskExec->onTestStarted(slot);
    statusBar()->showMessage(
        tr("已向工位 #%1 下发老化任务，任务号=%2").arg(slot + 1).arg(taskId),
        5000);
}

/** @brief 响应「导出结果」（当前为占位提示，功能未上线）。 */
void MainWindow::onExportResultsRequested()
{
    QMessageBox::information(this, tr("导出"), tr("导出功能即将上线。"));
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
