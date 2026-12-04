/**
 * @file main.cpp
 * @brief RelayTesterHost 程序入口。
 *
 * 启动顺序（顺序不可调换）：
 *   1. 创建运行时目录   —— QDir::mkpath 幂等，重复调用无副作用
 *   2. 初始化日志       —— 越早越好，后续所有模块的错误都能被记录
 *   3. 打开数据库       —— DDL + 种子数据幂等执行（CREATE IF NOT EXISTS / INSERT OR IGNORE）
 *   4. 主窗口首页       —— 进入功能时认证
 *   5. 主窗口事件循环
 *
 * 便携目录结构（均位于 exe 同级）：
 *   data/relay.db          —— SQLite 数据库，用户数据
 *   logs/yyyyMMdd.log      —— 按日期分片的运行日志
 *   config/settings.ini    —— 用户配置（IP、主题、参数等）
 */
#include "Application.h"
#include "persist/Schema.h"
#include "persist/Repository/CalibTaskRepo.h"
#include "persist/Repository/UserRepo.h"
#include "persist/Repository/SystemConfigRepo.h"
#include "service/AuthService.h"
#include "util/Settings.h"
#include "util/Logger.h"
#include "util/ThemeManager.h"
#include "ui/MainWindow.h"
#include <QCoreApplication>
#include <QDir>
#include <QQuickView>
#include <QQuickItem>
#include <QScreen>

#include <cstdlib>

/**
 * @brief 程序入口：按序完成运行时目录创建、日志初始化、数据库初始化、登录认证与主窗口启动。
 * @param argc 命令行参数个数
 * @param argv 命令行参数数组
 * @return 用户取消登录时直接返回 0；否则返回 Qt 事件循环退出码
 */
int main(int argc, char *argv[])
{
    // Qt6 默认已启用高 DPI 缩放，显式设置策略确保 Windows 125%/150% 缩放下界面清晰
    QApplication::setHighDpiScaleFactorRoundingPolicy(
        Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);

    Application app(argc, argv);

    // ① 确保三个运行时目录存在
    //    mkpath 在目录已存在时静默成功，不会清空已有内容
    const QString base = QCoreApplication::applicationDirPath();
    QDir().mkpath(base + "/data");
    QDir().mkpath(base + "/logs");
    QDir().mkpath(base + "/config");

    // ② 初始化日志系统
    Logger::init(base + "/logs");
    Logger::info("Main", QString("RelayTesterHost %1 启动").arg(APP_VERSION));

    // 依赖注入：Settings 写配置审计时通过该回调取当前登录用户，
    // 避免 util/Settings 反向依赖 service/AuthService（S1-3）
    Settings::instance()->setAuditActorProvider([] {
        return AuthService::instance()->currentUser().username;
    });

    // ③ 初始化数据库（唯一入口：打开 + 旧结构迁移 + 幂等建表 + 种子数据）
    QString dbError;
    if (Schema::ensureInitialized(Settings::instance()->dbPath(), &dbError)) {
        Logger::info("Main", "数据库就绪：" + Settings::instance()->dbPath());

        // 补充运行时才能确定的静态配置（editable=0，只读）
        auto *sysCfg = SystemConfigRepo::instance();
        sysCfg->setValue("qt_version",  qVersion());
        sysCfg->setValue("build_date",  QStringLiteral("%1 %2").arg(QStringLiteral(__DATE__), QStringLiteral(__TIME__)));
        sysCfg->setValue("db_path",     Settings::instance()->dbPath());
        sysCfg->setValue("config_file", QCoreApplication::applicationDirPath() + QStringLiteral("/config/settings.ini"));
        Logger::info("Main", "运行时静态配置已写入 system_config");

        // 从 system_config 表读取所有配置并同步到 INI
        Settings::instance()->syncSystemConfigFromDb();
        Logger::info("Main", "system_config 已同步到 INI");

        // 保留板卡侧可能仍在执行的任务，连接后再核对运行身份。
        if (!CalibTaskRepo::recoverInterruptedTasks()) {
            Logger::error("Main", "启动任务状态恢复失败，禁止进入试验工作台");
            return EXIT_FAILURE;
        }
        Logger::info("Main", "未下发任务已中止，已下发任务等待板卡状态核对");
    } else {
        Logger::error("Main", "数据库初始化失败：" + dbError);
        QQuickView errorView;
        errorView.setTitle(QStringLiteral("数据库初始化失败"));
        errorView.setResizeMode(QQuickView::SizeRootObjectToView);
        errorView.setInitialProperties({
            {"message", QStringLiteral("无法打开或初始化本地数据库，程序不能继续登录。\n\n%1\n\n"
                                       "请关闭其他正在运行的客户端后重试。").arg(dbError)}
        });
        errorView.setSource(QUrl(QStringLiteral("qrc:/qml/StartupError.qml")));
        if (auto *page = errorView.rootObject()) {
            QObject::connect(page, SIGNAL(closeRequested()), &errorView, SLOT(close()));
            const QSize available = errorView.screen()->availableGeometry().size();
            errorView.resize(qMin(560, qMax(1, available.width() - 32)),
                             qMin(400, qMax(1, available.height() - 48)));
            errorView.show();
            app.exec();
        }
        return EXIT_FAILURE;
    }

    ThemeManager::instance()->loadDefaultTheme();

    // 数据库就绪后恢复上次登录，首次使用或主动退出后仍由入口要求认证。
    AuthService::instance()->restoreSession();
    MainWindow w;
    if (w.status() != QQuickView::Ready)
        return EXIT_FAILURE;
    // 使用系统标题栏提供最小化、最大化和关闭操作。
    w.show();

    return app.exec();
}
