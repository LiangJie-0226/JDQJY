#include "Settings.h"
#include "SettingMeta.h"
#include "persist/Repository/SystemConfigRepo.h"
#include "persist/Repository/SystemConfigAuditRepo.h"
#include <QCoreApplication>
#include <QDir>

/**
 * @file Settings.cpp
 * @brief 应用配置管理实现（便携 INI 模式）。
 *
 * 存储策略：<exe 所在目录>/config/settings.ini
 *
 * 便携模式的好处：
 *   - 配置随程序目录一起移动或备份
 *   - 更新程序（替换 exe）不会丢失用户设置
 *   - 无需 Windows 注册表或 %AppData%，方便离线部署
 */

Settings *Settings::instance()
{
    static Settings inst; // C++11 静态局部变量，线程安全的单例
    return &inst;
}

Settings::Settings()
    : m_settings(QCoreApplication::applicationDirPath() + "/config/settings.ini",
                 QSettings::IniFormat)
{
    // 首次运行时 config/ 可能不存在，提前创建避免 QSettings 写入失败
    QDir().mkpath(QCoreApplication::applicationDirPath() + "/config");
}

QVariant Settings::value(const QString &key, const QVariant &defaultValue) const
{
    return m_settings.value(key, defaultValue);
}

void Settings::setValue(const QString &key, const QVariant &value)
{
    m_settings.setValue(key, value);
}

QString Settings::dbPath() const
{
    // 默认：<exe 目录>/data/relay.db
    // 运维人员可通过 settings.ini 中的 dbPath 键重定向到其他位置（如网络驱动器）
    const QString defaultPath =
        QCoreApplication::applicationDirPath() + "/data/relay.db";
    return value("dbPath", defaultPath).toString();
}

void Settings::setDbPath(const QString &path)
{
    setValue("dbPath", path);
}

QString Settings::lastSerialPort() const
{
    return value("lastSerialPort").toString();
}

void Settings::setLastSerialPort(const QString &port)
{
    setValue("lastSerialPort", port);
}

/**
 * @brief 启动时把 DB 中的 Db 类配置灌进 INI（DB 是真相源，INI 作缓存）。
 *
 * 决策 4C：按 SettingMeta::storage 路由真相源
 *   Db 项：DB 是真相源，启动时从 DB 灌进 INI 作 cache；保存时 INI -> DB
 *   Ini 项：INI 是真相源，DB 不参与
 */
void Settings::syncSystemConfigFromDb()
{
    auto *repo = SystemConfigRepo::instance();
    const auto configs = repo->findAll();

    for (const auto &meta : defaultSettingMetas()) {
        if (meta.storage != SettingStorage::Db) continue;
        // SettingMeta.key 形如 "system_config/foo"，DB 表存的是去掉前缀后的 "foo"
        const QString dbKey = meta.key.section('/', 1);
        if (configs.contains(dbKey))
            m_settings.setValue(meta.key, configs.value(dbKey));
    }
}

/**
 * @brief 保存时把 INI 中的 Db 类配置写回 DB，关键项（决策 3B）变更时追加审计记录。
 */
void Settings::syncSystemConfigToDb()
{
    auto *repo = SystemConfigRepo::instance();
    const auto &critical = SystemConfigAuditRepo::criticalKeys();
    // 审计操作人由装配层注入（main.cpp → AuthService），未注入时为空
    const QString actor = m_auditActorProvider ? m_auditActorProvider() : QString();

    QHash<QString, QString> values;
    for (const auto &meta : defaultSettingMetas()) {
        if (meta.storage != SettingStorage::Db) continue;
        const QString dbKey = meta.key.section('/', 1);
        const QString newValue = m_settings.value(meta.key).toString();
        values[dbKey] = newValue;

        // 决策 3B：仅 critical key 变更时写审计
        if (critical.contains(dbKey)) {
            const QString oldValue = repo->value(dbKey, QString());
            if (oldValue != newValue)
                SystemConfigAuditRepo::append(dbKey, oldValue, newValue, actor);
        }
    }
    if (!values.isEmpty())
        repo->setValues(values);
}

QList<QPair<QString, QString>> Settings::systemConfigByCategory(const QString &category) const
{
    return SystemConfigRepo::instance()->findByCategory(category);
}

void Settings::setAuditActorProvider(std::function<QString()> provider)
{
    m_auditActorProvider = std::move(provider);
}
