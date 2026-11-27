/**
 * @file Application.cpp
 * @brief 自定义应用程序类实现文件
 *
 * 实现应用级初始化逻辑：设置应用标识信息并加载默认工业深蓝主题。
 */
#include "Application.h"
#include "util/ThemeManager.h"
#include "util/WindowChrome.h"
#include "ui/widget/IndustrialFilePicker.h"
#include <QIcon>
#include <QFile>
#include <QCoreApplication>
#include <QEvent>
#include <QPalette>
#include <QQuickItem>
#include <QQuickView>
#include <QWindow>
#include <QtQml/qqml.h>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
QColor quickViewBackground(const QQuickView *view)
{
    const auto *page = view->rootObject();
    const QColor pageColor = page ? page->property("color").value<QColor>() : QColor();
    return pageColor.isValid() && pageColor.alpha() == 255
        ? pageColor : QGuiApplication::palette().color(QPalette::Window);
}

#ifdef Q_OS_WIN
constexpr auto firstFramePainted = "_relayFirstFramePainted";
#endif
}

/**
 * @brief 构造函数
 * @param argc 命令行参数个数引用
 * @param argv 命令行参数数组
 *
 * 初始化基类 QApplication，同时设置应用名称、组织名称，
 * 并通过 ThemeManager 加载默认主题样式。
 */
Application::Application(int &argc, char **argv)
    : QApplication(argc, argv)
{
    setApplicationName("RelayTesterHost");
    setOrganizationName("Relabo");
    qmlRegisterSingletonType<IndustrialFilePicker>("Relay.Ui", 1, 0, "IndustrialFilePicker",
        [](QQmlEngine *, QJSEngine *) -> QObject * { return new IndustrialFilePicker; });

    // 文件优先加载图标：静态文件可替换，QRC 内嵌作备用
    const QString icoFile = QCoreApplication::applicationDirPath() + "/app.ico";
    QIcon icon = QFile::exists(icoFile) ? QIcon(icoFile) : QIcon(":/icons/app.ico");
    if (!icon.isNull())
        setWindowIcon(icon);

    // Load industrial deep-blue theme by default
    ThemeManager::instance()->loadDefaultTheme();
#ifdef Q_OS_WIN
    installNativeEventFilter(this);
#endif
}

bool Application::notify(QObject *receiver, QEvent *event)
{
    const bool showing = event && event->type() == QEvent::Show;
    if (showing) {
        if (auto *view = qobject_cast<QQuickView *>(receiver); view && view->isTopLevel()) {
            view->setColor(quickViewBackground(view));
#ifdef Q_OS_WIN
            if (!view->property(firstFramePainted).isValid()) {
                view->setProperty(firstFramePainted, false);
                connect(view, &QQuickWindow::frameSwapped, view, [view] {
                    view->setProperty(firstFramePainted, true);
                }, Qt::ConnectionType(Qt::QueuedConnection | Qt::SingleShotConnection));
            }
#endif
        }
    }
    const bool handled = QApplication::notify(receiver, event);
    if (showing) {
        auto *window = qobject_cast<QWindow *>(receiver);
        if (window && window->isTopLevel() && window->type() != Qt::Popup && window->type() != Qt::ToolTip) {
            const bool dark = ThemeManager::instance()->currentTheme()
                              != QStringLiteral("light");
            WindowChrome::applyTitleBar(window, dark);
        }
    }
    return handled;
}

#ifdef Q_OS_WIN
bool Application::nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result)
{
    if (eventType != "windows_generic_MSG" || !message)
        return false;

    const auto *msg = static_cast<const MSG *>(message);
    if (msg->message != WM_ERASEBKGND || !msg->wParam)
        return false;

    for (QWindow *window : topLevelWindows()) {
        auto *view = qobject_cast<QQuickView *>(window);
        if (!view || !view->handle() || reinterpret_cast<HWND>(view->winId()) != msg->hwnd)
            continue;
        if (view->property(firstFramePainted).toBool())
            return false;

        // 首帧提交前 Windows 可能先擦除客户区，直接用相同底色填充。
        RECT clientRect{};
        if (!GetClientRect(msg->hwnd, &clientRect))
            return false;
        const QColor color = quickViewBackground(view);
        const HBRUSH brush = CreateSolidBrush(RGB(color.red(), color.green(), color.blue()));
        if (!brush)
            return false;
        const bool painted = FillRect(reinterpret_cast<HDC>(msg->wParam), &clientRect, brush) != 0;
        DeleteObject(brush);
        if (!painted)
            return false;
        if (result)
            *result = 1;
        return true;
    }
    return false;
}
#endif
