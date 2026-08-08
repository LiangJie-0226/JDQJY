/**
 * @file LoginDialog.cpp
 * @brief LoginDialog 实现：登录卡片 UI、密码显隐、认证与记住账号。
 */
#include "LoginDialog.h"
#include "service/AuthService.h"
#include "model/User.h"
#include "util/WindowChrome.h"

#include <QShowEvent>

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QCheckBox>
#include <QFrame>
#include <QAction>
#include <QPainter>
#include <QPainterPath>
#include <QLinearGradient>
#include <QIcon>
#include <QFile>
#include <QCoreApplication>
#include <QSettings>
#include <QGuiApplication>
#include <QScreen>

// 登录页 Logo 图标：56×56，加载项目 app.ico
namespace {
class LoginLogoMark : public QWidget {
public:
    explicit LoginLogoMark(QWidget *parent = nullptr) : QWidget(parent) { setFixedSize(56, 56); }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);

        // 圆角裁剪
        QPainterPath clip;
        clip.addRoundedRect(rect(), 14, 14);
        p.setClipPath(clip);

        // 优先加载 exe 同级 icons/app.ico，回退到 QRC
        const QString file = QCoreApplication::applicationDirPath() + "/icons/app.ico";
        const QIcon icon = QFile::exists(file) ? QIcon(file) : QIcon(":/icons/app.ico");
        const QPixmap pix = icon.pixmap(size() * devicePixelRatioF());
        if (!pix.isNull()) {
            p.drawPixmap(rect(), pix);
        } else {
            // 回退：渐变方块
            QLinearGradient g(0, 0, 56, 56);
            g.setColorAt(0,    QColor("#55d8ff"));
            g.setColorAt(0.55, QColor("#5b7cff"));
            g.setColorAt(1,    QColor("#aa7bff"));
            p.setPen(Qt::NoPen);
            p.setBrush(g);
            p.drawRect(rect());
        }
    }
};

// 文件优先加载眼睛图标，回退到 QRC（替换只需覆盖 icons/ 目录下的对应 svg）
inline QIcon eyeIcon(bool open)
{
    const QString name = open ? "eye-open" : "eye-closed";
    const QString file = QCoreApplication::applicationDirPath() + "/icons/" + name + ".svg";
    return QFile::exists(file) ? QIcon(file) : QIcon(":/icons/" + name + ".svg");
}
} // namespace

/**
 * @brief 构造函数：设置窗口属性、连接认证失败信号、构建登录卡片 UI 并居中显示。
 * @param parent 父窗口指针
 */
LoginDialog::LoginDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle("登录 — 继电器智能校验装置");
    setFixedWidth(420);
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

    // AuthService 登录失败 → 显示错误原因
    connect(AuthService::instance(), &AuthService::loginFailed,
            this, [this](const QString &reason) {
        m_labelError->setText(reason);
        m_labelError->show();
        m_editPassword->clear();
        m_editPassword->setFocus();
    });

    // ===== 外层布局 =====
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(24, 32, 24, 24);
    outer->setSpacing(0);

    // ===== 登录卡片（GlassPanel） =====
    auto *card = new QFrame(this);
    card->setObjectName("GlassPanel");
    auto *cl = new QVBoxLayout(card);
    cl->setContentsMargins(32, 32, 32, 32);
    cl->setSpacing(0);

    // Logo（居中）
    auto *logoRow = new QHBoxLayout();
    logoRow->setAlignment(Qt::AlignHCenter);
    logoRow->addWidget(new LoginLogoMark(card));
    cl->addLayout(logoRow);
    cl->addSpacing(16);

    // 标题
    auto *lblTitle = new QLabel("继电器智能校验装置", card);
    lblTitle->setAlignment(Qt::AlignHCenter);
    lblTitle->setStyleSheet("font-size:18px; font-weight:700; color:#ebf3ff;");
    cl->addWidget(lblTitle);
    cl->addSpacing(4);

    auto *lblSub = new QLabel("JDQJY V3.0", card);
    lblSub->setAlignment(Qt::AlignHCenter);
    lblSub->setStyleSheet(
        "font-size:11px; color:#8ea6c7;"
        "font-family:'JetBrains Mono','Cascadia Mono','Consolas',monospace;");
    cl->addWidget(lblSub);
    cl->addSpacing(28);

    // 账号
    auto *lblUser = new QLabel("账号", card);
    lblUser->setStyleSheet("color:#8ea6c7; font-size:12px;");
    cl->addWidget(lblUser);
    cl->addSpacing(4);
    m_editUsername = new QLineEdit(card);
    m_editUsername->setPlaceholderText("请输入账号");
    m_editUsername->setText("admin");
    cl->addWidget(m_editUsername);
    cl->addSpacing(14);

    // 密码（含小眼睛切换显隐）
    auto *lblPwd = new QLabel("密码", card);
    lblPwd->setStyleSheet("color:#8ea6c7; font-size:12px;");
    cl->addWidget(lblPwd);
    cl->addSpacing(4);
    m_editPassword = new QLineEdit(card);
    m_editPassword->setPlaceholderText("请输入密码");
    m_editPassword->setText("admin123");
    m_editPassword->setEchoMode(QLineEdit::Password);
    connect(m_editPassword, &QLineEdit::returnPressed, this, &LoginDialog::doLogin);

    // 小眼睛嵌入输入框尾部：初始为"遮盖"图标，点击后切换
    auto *eyeAction = new QAction(eyeIcon(false), QString(), m_editPassword);
    m_editPassword->addAction(eyeAction, QLineEdit::TrailingPosition);
    connect(eyeAction, &QAction::triggered, this, [this, eyeAction]() {
        const bool hidden = (m_editPassword->echoMode() == QLineEdit::Password);
        m_editPassword->setEchoMode(hidden ? QLineEdit::Normal : QLineEdit::Password);
        eyeAction->setIcon(eyeIcon(hidden)); // hidden→切换为 open 图标
    });

    cl->addWidget(m_editPassword);
    cl->addSpacing(16);

    // 记住登录状态
    m_chkRemember = new QCheckBox("记住登录状态", card);
    m_chkRemember->setStyleSheet("color:#8ea6c7; font-size:12px;");
    m_chkRemember->setChecked(true);
    cl->addWidget(m_chkRemember);
    cl->addSpacing(10);

    // 错误提示（默认隐藏）
    m_labelError = new QLabel(card);
    m_labelError->setAlignment(Qt::AlignCenter);
    m_labelError->setStyleSheet("color:#ff5378; font-size:11px; min-height:16px;");
    m_labelError->hide();
    cl->addWidget(m_labelError);
    cl->addSpacing(8);

    // 登录按钮
    m_btnLogin = new QPushButton("登录系统", card);
    m_btnLogin->setObjectName("SolidBtn");
    m_btnLogin->setMinimumHeight(44);
    m_btnLogin->setStyleSheet("QPushButton#SolidBtn { font-size:14px; font-weight:600; }");
    connect(m_btnLogin, &QPushButton::clicked, this, &LoginDialog::doLogin);
    cl->addWidget(m_btnLogin);

    outer->addWidget(card);
    outer->addSpacing(16);

    // 页脚
    auto *footer = new QLabel("JDQJY V3.0 · 继电器智能校验装置 · 2026", this);
    footer->setAlignment(Qt::AlignHCenter);
    footer->setStyleSheet(
        "color:#4a6280; font-size:10px;"
        "font-family:'JetBrains Mono','Consolas',monospace;");
    outer->addWidget(footer);

    // 恢复上次记住的账号
    QSettings s;
    if (s.value("login/remember", false).toBool()) {
        m_chkRemember->setChecked(true);
        const QString saved = s.value("login/username").toString();
        if (!saved.isEmpty())
            m_editUsername->setText(saved);
    }

    // 居中屏幕
    if (const QScreen *sc = QGuiApplication::primaryScreen()) {
        adjustSize();
        move(sc->availableGeometry().center() - rect().center());
    }
}

/**
 * @brief 首次显示时应用深色标题栏（必须在窗口原生化后调用，否则 winId() 为空）。
 * @param e 显示事件
 */
void LoginDialog::showEvent(QShowEvent *e)
{
    QDialog::showEvent(e);
    // 必须在窗口已被原生化（first show）后调用，否则 winId() 为空
    WindowChrome::applyDarkTitleBar(this);
}

/**
 * @brief 执行登录：禁用按钮防重复提交，认证成功后按「记住登录状态」写 QSettings 并 accept()；
 *        失败原因由 AuthService::loginFailed 信号回填到错误标签。
 */
void LoginDialog::doLogin()
{
    m_labelError->hide();
    m_btnLogin->setEnabled(false);

    User u = AuthService::instance()->login(
        m_editUsername->text().trimmed(),
        m_editPassword->text());

    m_btnLogin->setEnabled(true);

    if (!u.isValid()) return; // loginFailed 信号已更新 m_labelError

    QSettings s;
    if (m_chkRemember->isChecked()) {
        s.setValue("login/remember", true);
        s.setValue("login/username", m_editUsername->text().trimmed());
    } else {
        s.remove("login/remember");
        s.remove("login/username");
    }
    accept();
}
