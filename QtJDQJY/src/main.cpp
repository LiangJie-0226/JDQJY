#include "Application.h"
#include "persist/Database.h"
#include "persist/Schema.h"
#include "persist/Repository/UserRepo.h"
#include "persist/Repository/SystemConfigRepo.h"
#include "util/Settings.h"
#include "util/Logger.h"
#include "ui/view/LoginDialog.h"
#include "ui/MainWindow.h"
#include <QCoreApplication>
#include <QDir>

// ──────────────────────────────────────────────────
// 启动顺序（顺序不可调换）：
//   1. 创建运行时目录   —— QDir::mkpath 幂等，重复调用无副作用
//   2. 初始化日志       —— 越早越好，后续所有模块的错误都能被记录
//   3. 打开数据库       —— DDL + 种子数据幂等执行（CREATE IF NOT EXISTS / INSERT OR IGNORE）
//   4. 登录对话框       —— 认证通过才进入主窗口，拒绝/关闭直接退出
//   5. 主窗口事件循环
//
// 便携目录结构（均位于 exe 同级）：
//   data/relay.db          —— SQLite 数据库，用户数据
//   logs/yyyyMMdd.log      —— 按日期分片的运行日志
//   config/settings.ini    —— 用户配置（IP、主题、参数等）
// ──────────────────────────────────────────────────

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

    // ③ 初始化数据库
    //    createStatements()：建表（IF NOT EXISTS，升级时幂等）
    //    seedStatements()  ：种子数据（INSERT OR IGNORE，重复启动安全）
    if (Database::instance()->open(Settings::instance()->dbPath())) {
        // 表结构迁移：若 system_config 缺少新字段，删除重建（数据为种子数据，可重建）
        auto migration = Database::instance()->exec(
            "SELECT COUNT(*) FROM pragma_table_info('system_config') WHERE name='editable'");
        if (migration.next() && migration.value(0).toInt() == 0) {
            Database::instance()->exec("DROP TABLE system_config");
            Logger::info("Main", "system_config 表结构已升级，旧表已删除");
        }

        for (const QString &sql : Schema::createStatements())
            Database::instance()->exec(sql);
        for (const QString &sql : Schema::seedStatements())
            Database::instance()->exec(sql);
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
    } else {
        Logger::error("Main", "数据库打开失败：" + Settings::instance()->dbPath());
        // 数据库失败时仍继续启动，登录界面会因查询失败给出提示
    }

    // ④ 登录认证：用户取消或关闭窗口则退出进程
    LoginDialog loginDlg;
    if (loginDlg.exec() != QDialog::Accepted)
        return 0;

    // ⑤ 主窗口
    MainWindow w;
    w.show();

    return app.exec();
}
