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
#include <QLinearGradient>
#include <QIcon>
#include <QFile>
#include <QCoreApplication>
#include <QSettings>
#include <QGuiApplication>
#include <QScreen>

// 登录页品牌标识：56×56 圆角渐变块，与 UIv3 登录原型保持一致。
namespace {
class LoginLogoMark : public QWidget {
public:
    explicit LoginLogoMark(QWidget *parent = nullptr) : QWidget(parent) { setFixedSize(56, 56); }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);

        QLinearGradient background(0, 0, width(), height());
        background.setColorAt(0.0, QColor(85, 216, 255, 54));
        background.setColorAt(1.0, QColor(84, 143, 255, 28));
        p.setBrush(background);
        p.setPen(QPen(QColor(85, 216, 255, 128), 1.0));
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 14, 14);

        QFont brandFont = font();
        brandFont.setPixelSize(24);
        brandFont.setWeight(QFont::Bold);
        p.setFont(brandFont);
        p.setPen(QColor(QStringLiteral("#55d8ff")));
        p.drawText(rect(), Qt::AlignCenter, QStringLiteral("R"));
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
    setObjectName(QStringLiteral("LoginDialog"));
    setFixedSize(420, 470);
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
    setStyleSheet(QStringLiteral(R"(
        QDialog#LoginDialog {
            background-color: #08111f;
        }
        QFrame#LoginCard {
            background-color: rgba(255,255,255,8);
            border: 1px solid rgba(84,143,255,36);
            border-radius: 12px;
        }
        QLineEdit#LoginInput {
            min-height: 36px;
            max-height: 36px;
            padding: 0 12px;
            background-color: #08111f;
            color: #ebf3ff;
            border: 1px solid rgba(84,143,255,64);
            border-radius: 8px;
            font-size: 13px;
        }
        QLineEdit#LoginInput:focus {
            border-color: rgba(85,216,255,160);
        }
        QCheckBox#LoginRemember {
            color: #ebf3ff;
            font-size: 12px;
            spacing: 8px;
        }
        QCheckBox#LoginRemember::indicator {
            width: 14px;
            height: 14px;
            border-radius: 3px;
            border: 1px solid rgba(85,216,255,130);
            background-color: #08111f;
        }
        QCheckBox#LoginRemember::indicator:checked {
            background-color: #55d8ff;
            border-color: #55d8ff;
            image: url(:/icons/check.svg);
        }
        QPushButton#LoginButton {
            padding: 0 16px;
            background-color: #49bfdf;
            border: 1px solid rgba(85,216,255,210);
            border-radius: 8px;
            color: #062033;
            font-size: 14px;
            font-weight: 700;
        }
        QPushButton#LoginButton:hover {
            background-color: #6ee2ff;
        }
        QPushButton#LoginButton:pressed {
            background-color: #3eb6d8;
        }
        QPushButton#LoginButton:disabled {
            background-color: rgba(85,216,255,70);
            border-color: rgba(85,216,255,90);
            color: rgba(6,32,51,130);
        }
    )"));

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
    outer->setContentsMargins(24, 20, 24, 14);
    outer->setSpacing(0);

    // ===== 登录卡片（GlassPanel） =====
    auto *card = new QFrame(this);
    card->setObjectName(QStringLiteral("LoginCard"));
    card->setFixedSize(372, 380);
    auto *cl = new QVBoxLayout(card);
    cl->setContentsMargins(32, 16, 32, 16);
    cl->setSpacing(0);

    // Logo（居中）
    auto *logoRow = new QHBoxLayout();
    logoRow->setAlignment(Qt::AlignHCenter);
    logoRow->addWidget(new LoginLogoMark(card));
    cl->addLayout(logoRow);
    cl->addSpacing(12);

    // 标题
    auto *lblTitle = new QLabel("继电器智能校验装置", card);
    lblTitle->setAlignment(Qt::AlignHCenter);
    lblTitle->setStyleSheet("font-size:18px; font-weight:700; color:#ebf3ff;");
    cl->addWidget(lblTitle);
    cl->addSpacing(2);

    auto *lblSub = new QLabel("RELAY CALIBRATION STATION V2.0", card);
    lblSub->setAlignment(Qt::AlignHCenter);
    lblSub->setStyleSheet(
        "font-size:11px; color:#8ea6c7;"
        "font-family:'JetBrains Mono','Cascadia Mono','Consolas',monospace;");
    cl->addWidget(lblSub);
    cl->addSpacing(18);

    // 账号
    auto *lblUser = new QLabel("账号", card);
    lblUser->setStyleSheet("color:#8ea6c7; font-size:12px;");
    cl->addWidget(lblUser);
    cl->addSpacing(4);
    m_editUsername = new QLineEdit(card);
    m_editUsername->setObjectName(QStringLiteral("LoginInput"));
    m_editUsername->setPlaceholderText("请输入账号");
    m_editUsername->setText("admin");
    connect(m_editUsername, &QLineEdit::returnPressed, this, &LoginDialog::doLogin);
    cl->addWidget(m_editUsername);
    cl->addSpacing(10);

    // 密码（含小眼睛切换显隐）
    auto *lblPwd = new QLabel("密码", card);
    lblPwd->setStyleSheet("color:#8ea6c7; font-size:12px;");
    cl->addWidget(lblPwd);
    cl->addSpacing(4);
    m_editPassword = new QLineEdit(card);
    m_editPassword->setObjectName(QStringLiteral("LoginInput"));
    m_editPassword->setPlaceholderText("请输入密码");
    // 开发联调阶段保留默认凭据，正式发布前再由安全配置统一移除。
    m_editPassword->setText(QStringLiteral("admin123"));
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
    cl->addSpacing(12);

    // 记住登录状态
    m_chkRemember = new QCheckBox("记住登录状态", card);
    m_chkRemember->setObjectName(QStringLiteral("LoginRemember"));
    m_chkRemember->setFixedHeight(18);
    m_chkRemember->setChecked(true);
    cl->addWidget(m_chkRemember);
    cl->addSpacing(4);

    // 错误提示（默认隐藏）
    m_labelError = new QLabel(card);
    m_labelError->setAlignment(Qt::AlignCenter);
    m_labelError->setStyleSheet("color:#ff5378; font-size:11px;");
    m_labelError->setFixedHeight(14);
    m_labelError->clear();
    cl->addWidget(m_labelError);
    cl->addSpacing(4);

    // 登录按钮
    m_btnLogin = new QPushButton("登录系统", card);
    m_btnLogin->setObjectName(QStringLiteral("LoginButton"));
    m_btnLogin->setFixedHeight(44);
    m_btnLogin->setDefault(true);
    m_btnLogin->setAutoDefault(true);
    connect(m_btnLogin, &QPushButton::clicked, this, &LoginDialog::doLogin);
    cl->addWidget(m_btnLogin);

    setTabOrder(m_editUsername, m_editPassword);
    setTabOrder(m_editPassword, m_chkRemember);
    setTabOrder(m_chkRemember, m_btnLogin);

    outer->addWidget(card, 0, Qt::AlignHCenter);
    outer->addSpacing(16);

    // 页脚
    auto *footer = new QLabel("继电器智能校验装置 · 2026", this);
    footer->setAlignment(Qt::AlignHCenter);
    footer->setStyleSheet(
        "color:#4a6280; font-size:10px;"
        "font-family:'JetBrains Mono','Consolas',monospace;");
    outer->addWidget(footer);
    outer->addStretch(1);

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
    m_labelError->clear();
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
