/**
 * @file window_guard_test.cpp
 * @brief 试验运行中关闭窗口、退出登录的确认回归。
 *
 * 确认逻辑只取决于“是否有工位在运行或等待启动”，所以这里不启动真实试验，也不需要电源和板卡：
 * 直接让工作台进入运行状态，再验证关闭窗口和退出登录被拦下。
 */
#include <QtTest>
#include <QDir>
#include <QJSEngine>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>

#include <functional>
#include <memory>

#include "comm/DeviceConnectionService.h"
#include "persist/Schema.h"
#include "service/AuthService.h"
#include "ui/MainWindow.h"
#include "ui/view/TaskExecuteView.h"
#include "ui/widget/IndustrialFilePicker.h"
#include "util/Logger.h"
#include "util/Settings.h"

namespace {

bool waitFor(const std::function<bool()> &condition, int timeoutMs = 5000)
{
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < timeoutMs)
        QTest::qWait(5);
    return condition();
}

/** @brief 一次用例专属的上位机主窗口及其运行环境（临时数据库、随机 TCP 端口）。 */
class HostWindow
{
public:
    /** @brief 打开临时数据库并以随机端口启动主窗口；失败时返回 false 并写出原因。 */
    bool open(QString *error)
    {
        if (!temporaryDir.isValid()) {
            *error = QStringLiteral("无法创建临时目录");
            return false;
        }
        Logger::init(temporaryDir.filePath(QStringLiteral("logs")));
        /* QML 页面通过 Relay.Ui 单例打开文件对话框；上位机在 main() 里注册，这里注册一次即可。 */
        static const bool pickerRegistered = qmlRegisterSingletonType<IndustrialFilePicker>(
            "Relay.Ui", 1, 0, "IndustrialFilePicker",
            [](QQmlEngine *, QJSEngine *) -> QObject * { return new IndustrialFilePicker; });
        Q_UNUSED(pickerRegistered);
        if (!Schema::ensureInitialized(temporaryDir.filePath(QStringLiteral("guard.db")), error))
            return false;
        /* 主窗口构造时读取当前登录用户：数据库打开后用种子库里的默认管理员账号登录。 */
        if (!AuthService::instance()->login(QStringLiteral("admin"), QStringLiteral("admin123")).isValid()) {
            *error = QStringLiteral("默认管理员账号 admin/admin123 无法登录");
            return false;
        }
        /* 0 表示由系统分配空闲端口：不与正在运行的上位机、模拟器或耐久测试抢 6000。 */
        previousPort = Settings::instance()->value("device/port");
        Settings::instance()->setValue("device/port", 0);
        window = std::make_unique<MainWindow>();
        if (!window->rootObject()) {
            *error = QStringLiteral("无法加载主界面");
            return false;
        }
        connection = window->findChild<DeviceConnectionService *>();
        workbench = window->findChild<TaskExecuteView *>();
        if (!connection || !workbench) {
            *error = QStringLiteral("主窗口里找不到连接服务或工作台");
            return false;
        }
        window->resize(1024, 600);
        window->show();
        /* 等首帧提交后再继续：窗口尚未完成首次布局时弹出独立窗口，QML 会报一次绑定循环告警。 */
        int frames = 0;
        const QMetaObject::Connection frameCounter = QObject::connect(
            window.get(), &QQuickWindow::frameSwapped, window.get(), [&frames] { ++frames; });
        waitFor([&] { return frames > 0; });
        QObject::disconnect(frameCounter);
        return true;
    }

    ~HostWindow()
    {
        window.reset();
        if (previousPort.isValid())
            Settings::instance()->setValue("device/port", previousPort);
        else
            Settings::instance()->remove("device/port");
    }

    /** @brief “试验进行中”确认框；主窗口加载后才有。 */
    QObject *busyDialog() const
    {
        return window->rootObject()->findChild<QObject *>(QStringLiteral("busyConfirmDialog"));
    }

    /** @brief 顶栏当前记录的确认提示文字；为空表示从未要求确认。 */
    QString busyPrompt() const
    {
        auto *header = window->rootObject()->findChild<QQuickItem *>(QStringLiteral("mainHeader"));
        return header ? header->property("busyPrompt").toString() : QString();
    }

    /** @brief 让工位 1 进入运行状态：只改工作台状态，不涉及电源和板卡。 */
    void markRunning() const
    {
        workbench->onTestStarted(0, 1U, QStringLiteral("calib-1"), QStringLiteral("sub-1"));
    }

    QTemporaryDir temporaryDir;
    std::unique_ptr<MainWindow> window;
    DeviceConnectionService *connection = nullptr;
    TaskExecuteView *workbench = nullptr;

private:
    QVariant previousPort;
};
} // namespace

class WindowGuardTest final : public QObject
{
    Q_OBJECT

private slots:
    void closesImmediatelyWhenIdle();
    void closeIsHeldWhileTestsRun();
    void logoutIsHeldWhileTestsRun();
};

void WindowGuardTest::closesImmediatelyWhenIdle()
{
    QString error;
    HostWindow host;
    QVERIFY2(host.open(&error), qPrintable(error));
    QVERIFY(waitFor([&] { return host.connection->listenPort() > 0; }));
    QVERIFY(host.window->isVisible());
    QVERIFY(!host.workbench->isBusy());

    /* 没有试验在跑：直接关闭，不打扰用户。 */
    host.window->close();

    QVERIFY(!host.window->isVisible());
    QVERIFY(host.busyPrompt().isEmpty());
}

void WindowGuardTest::closeIsHeldWhileTestsRun()
{
    QString error;
    HostWindow host;
    QVERIFY2(host.open(&error), qPrintable(error));
    QObject *dialog = host.busyDialog();
    QVERIFY2(dialog, "顶栏里找不到“试验进行中”确认框");
    host.markRunning();
    QVERIFY(host.workbench->isBusy());

    /* 1) 关闭请求被拦下：窗口仍在，确认框打开。 */
    host.window->close();
    QVERIFY(host.window->isVisible());
    QVERIFY2(!host.busyPrompt().isEmpty(), "试验运行中关闭窗口前应先确认");
    QTRY_VERIFY(dialog->property("visible").toBool());

    /* 2) 取消：窗口保持打开。 */
    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(host.window->isVisible());

    /* 3) 再次关闭并确认：窗口这才关闭。 */
    host.window->close();
    QTRY_VERIFY(dialog->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
    QTRY_VERIFY(!host.window->isVisible());
}

void WindowGuardTest::logoutIsHeldWhileTestsRun()
{
    QString error;
    HostWindow host;
    QVERIFY2(host.open(&error), qPrintable(error));
    QObject *dialog = host.busyDialog();
    QVERIFY2(dialog, "顶栏里找不到“试验进行中”确认框");
    const QString accountBefore = AuthService::instance()->currentUser().username;
    QVERIFY(!accountBefore.isEmpty());
    host.markRunning();
    QVERIFY(host.workbench->isBusy());

    /* 退出登录被拦下：确认框打开，窗口仍在，登录状态不变。 */
    QVERIFY(QMetaObject::invokeMethod(host.window.get(), "relogin"));
    QTRY_VERIFY(dialog->property("visible").toBool());
    QVERIFY(host.window->isVisible());
    QCOMPARE(AuthService::instance()->currentUser().username, accountBefore);

    /* 取消：不注销。确认后会展出登录框（模态），这里不自动操作它。 */
    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(host.window->isVisible());
    QCOMPARE(AuthService::instance()->currentUser().username, accountBefore);
}

QTEST_MAIN(WindowGuardTest)
#include "window_guard_test.moc"
