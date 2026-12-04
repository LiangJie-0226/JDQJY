/** @file LoginDialog.cpp @brief QML 登录界面与认证服务的连接。 */
#include "LoginDialog.h"
#include "ui/DisplayMode.h"

#include "service/AuthService.h"
#include "util/Logger.h"

#include <QEventLoop>
#include <QGuiApplication>
#include <QInputMethod>
#include <QQuickItem>
#include <QScreen>
#include <QSettings>
#include <QTimer>

LoginDialog::LoginDialog(QWindow *parent)
{
    setTitle(tr("登录系统"));
    setFlags(Qt::Dialog | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
    setTransientParent(parent);
    setModality(Qt::ApplicationModal);
    setResizeMode(QQuickView::SizeRootObjectToView);

    const QSettings settings;
    const bool remember = settings.value(QStringLiteral("login/remember"), false).toBool();
    setInitialProperties({
        {QStringLiteral("touchMode"), DisplayMode::touchEnabled()},
        {QStringLiteral("remember"), remember},
        {QStringLiteral("username"), remember ? settings.value(QStringLiteral("login/username")).toString()
                                               : QString()}
    });
    setSource(QUrl(QStringLiteral("qrc:/qml/LoginPage.qml")));
    if (auto *page = rootObject()) {
        auto *input = QGuiApplication::inputMethod();
        const auto updateKeyboard = [page, input] {
            page->setProperty("keyboardBounds",
                              input->isVisible() ? input->keyboardRectangle() : QRectF());
        };
        connect(input, &QInputMethod::visibleChanged, page, updateKeyboard);
        connect(input, &QInputMethod::keyboardRectangleChanged, page, updateKeyboard);
        connect(page, SIGNAL(loginRequested(QString,QString,bool)),
                this, SLOT(doLogin(QString,QString,bool)));
        connect(AuthService::instance(), &AuthService::loginFailed,
                page, [page](const QString &reason) { page->setProperty("errorText", reason); });
    } else {
        const QString message = tr("无法加载登录界面，请检查 Qt QML 运行模块。");
        Logger::error("Login", message);
        setInitialProperties({{"heading", tr("登录界面加载失败")}, {"message", message}});
        setSource(QUrl(QStringLiteral("qrc:/qml/StartupError.qml")));
        if (auto *errorPage = rootObject())
            connect(errorPage, SIGNAL(closeRequested()), this, SLOT(close()));
    }
    const int preferredHeight = rootObject() && rootObject()->implicitHeight() > 0
        ? qCeil(rootObject()->implicitHeight()) : 430;
    const auto *targetScreen = parent ? parent->screen() : QGuiApplication::primaryScreen();
    if (targetScreen) {
        const QRect available = targetScreen->availableGeometry();
        // 工作区还要容纳系统标题栏和边框，高 DPI 时限制的是客户区大小。
        const int clientWidth = qMin(460, qMax(1, available.width() - 24));
        const int clientHeight = qMin(preferredHeight, qMax(1, available.height() - 48));
        resize(clientWidth, clientHeight);
        setPosition(available.center() - QPoint(width() / 2, height() / 2));
    } else {
        resize(460, preferredHeight);
    }
}

bool LoginDialog::exec()
{
    if (!rootObject())
        return false;
    m_authenticated = false;
    QEventLoop loop;
    connect(this, &QWindow::visibleChanged, &loop, [this, &loop] {
        if (!isVisible())
            loop.quit();
    });
    show();
    // 初次布局能得到按当前字体与表单宽度计算的自然高度。
    QTimer::singleShot(0, this, [this] {
        auto *page = rootObject();
        if (!isVisible() || !page || !screen() || page->implicitHeight() <= 0)
            return;

        const QRect available = screen()->availableGeometry();
        resize(width(), qMin(qCeil(page->implicitHeight()), qMax(1, available.height() - 48)));
        setPosition(available.center() - QPoint(width() / 2, height() / 2));
    });
    // 登录结束后由调用方显示主窗口，避免退出程序的关闭语义。
    if (isVisible())
        loop.exec(QEventLoop::DialogExec);
    return m_authenticated;
}

void LoginDialog::doLogin(const QString &username, const QString &password, bool remember)
{
    const QString account = username.trimmed();
    if (!AuthService::instance()->login(account, password).isValid())
        return;

    QSettings settings;
    if (remember) {
        settings.setValue(QStringLiteral("login/remember"), true);
        settings.setValue(QStringLiteral("login/username"), account);
    } else {
        settings.remove(QStringLiteral("login/remember"));
        settings.remove(QStringLiteral("login/username"));
    }
    m_authenticated = true;
    hide();
}
