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
#include "Settings.h"
#include "SettingMeta.h"
#include "SettingsValidation.h"
#include "persist/Database.h"
#include "persist/TransactionGuard.h"
#include "persist/Repository/SystemConfigRepo.h"
#include "persist/Repository/SystemConfigAuditRepo.h"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <memory>

namespace {
bool portablePathKey(const QString &key)
{
    return key == QStringLiteral("dbPath") || key == QStringLiteral("archive/directory")
        || key == QStringLiteral("archive/backupDirectory")
        || key == QStringLiteral("system_config/report_output_dir")
        || key == QStringLiteral("system_config/testcase_template_dir");
}

QVariant portableStoredValue(const QString &key, const QVariant &value)
{
    // 数据库及归档固定随当前程序目录部署，不再接受旧安装位置重定向。
    if (key == QStringLiteral("dbPath")) return QStringLiteral("data/relay.db");
    if (key == QStringLiteral("archive/directory")) return QStringLiteral("data/archive");
    if (key == QStringLiteral("archive/backupDirectory")) return QStringLiteral("data/archive-backup");
    if (!portablePathKey(key) || value.toString().trimmed().isEmpty())
        return value;
    const QDir app(QCoreApplication::applicationDirPath());
    const QString path = QDir::cleanPath(QDir::fromNativeSeparators(value.toString().trimmed()));
    if (!QDir::isAbsolutePath(path))
        return path;
    const QString relative = app.relativeFilePath(path);
    // 自定义外部数据盘路径仍保留，只有程序目录内的路径改为便携形式。
    return relative != QStringLiteral("..") && !relative.startsWith(QStringLiteral("../"))
        && !QDir::isAbsolutePath(relative) ? QVariant(relative) : QVariant(path);
}

/**
 * @brief 配置文件路径，默认 <exe>/config/settings.ini。
 *
 * 测试运行器通过环境变量 RELAY_SETTINGS_FILE 指向临时文件：与上位机同目录的测试程序
 * 不会再改写上位机自己的配置（例如把电源留在模拟模式）。
 */
QString settingsFilePath()
{
    const QString override = qEnvironmentVariable("RELAY_SETTINGS_FILE");
    return override.isEmpty()
        ? QCoreApplication::applicationDirPath() + "/config/settings.ini" : override;
}
}

/**
 * @brief 获取 Settings 单例（惰性创建，线程安全）。
 * @return 单例指针。
 */
Settings *Settings::instance()
{
    static Settings inst; // C++11 静态局部变量，线程安全的单例
    return &inst;
}

/**
 * @brief 构造函数：绑定 <exe>/config/settings.ini 并确保目录存在。
 */
Settings::Settings()
    : m_settings(settingsFilePath(), QSettings::IniFormat)
{
    // 首次运行时配置目录可能不存在，提前创建避免 QSettings 写入失败
    QDir().mkpath(QFileInfo(m_settings.fileName()).absolutePath());
    const QVariantMap pathDefaults{
        {QStringLiteral("dbPath"), QStringLiteral("data/relay.db")},
        {QStringLiteral("archive/directory"), QStringLiteral("data/archive")},
        {QStringLiteral("archive/backupDirectory"), QStringLiteral("data/archive-backup")},
        {QStringLiteral("system_config/report_output_dir"), QStringLiteral("reports")},
        {QStringLiteral("system_config/testcase_template_dir"), QStringLiteral("data/templates")}
    };
    for (auto it = pathDefaults.cbegin(); it != pathDefaults.cend(); ++it) {
        const QVariant existing = m_settings.value(it.key());
        setValue(it.key(), existing.toString().trimmed().isEmpty() ? it.value() : existing);
    }
    // 模拟电源仅供本次联调显式启用，重启后恢复为不勾选。
    m_settings.setValue("power_supply/simulationEnabled", false);
    m_settings.sync();
    // 保留原卡槽1的实际串口，避免设置页以COM9缺省值覆盖已有接线配置。
    if (!m_settings.contains("power_supply/portName")
        && m_settings.contains("power_supply/slot1/portName"))
        m_settings.setValue("power_supply/portName", m_settings.value("power_supply/slot1/portName"));
    // 本次产品策略升级：一次性启用自动归档；之后尊重设置页显式关闭。
    if (m_settings.value("archive/policyVersion",0).toInt()<1) {
        const QDir data(QFileInfo(dbPath()).absolutePath());
        if(m_settings.value("archive/directory").toString().trimmed().isEmpty())
            setValue("archive/directory",data.filePath("archive"));
        if(m_settings.value("archive/backupDirectory").toString().trimmed().isEmpty())
            setValue("archive/backupDirectory",data.filePath("archive-backup"));
        m_settings.setValue("archive/enabled",true);
        m_settings.setValue("archive/policyVersion",1);
        m_settings.sync();
    }
}

/**
 * @brief 读取配置值，未命中时返回默认值。
 * @param key          配置键名。
 * @param defaultValue 键缺失时的回退值。
 * @return 配置值 QVariant。
 */
QVariant Settings::value(const QString &key, const QVariant &defaultValue) const
{
    const QVariant stored = m_settings.value(key, defaultValue);
    /* INI 里写成 @Invalid() 的键（无效写入）不会触发 QSettings 的默认值回退，会被读成 0 或 false；
       测试或异常退出可能留下这种值，这里一律按“未设置”处理，让默认值重新生效。 */
    const QVariant result = portableStoredValue(key, stored.isValid() ? stored : defaultValue);
    if (portablePathKey(key) && !result.toString().trimmed().isEmpty())
        return QDir::cleanPath(QDir(QCoreApplication::applicationDirPath()).absoluteFilePath(
            QDir::fromNativeSeparators(result.toString().trimmed())));
    return result;
}

/**
 * @brief 写入配置键值对，立即落盘到 INI 文件。
 * @param key   配置键名。
 * @param value 配置值。
 */
void Settings::setValue(const QString &key, const QVariant &value)
{
    m_settings.setValue(key, portableStoredValue(key, value));
}

void Settings::remove(const QString &key)
{
    m_settings.remove(key);
}

/**
 * @brief 获取当前程序目录下固定的数据库路径。
 * @return 数据库文件绝对路径。
 */
QString Settings::dbPath() const
{
    return QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("data/relay.db"));
}

/**
 * @brief 设置数据库文件路径（写入 settings.ini）。
 * @param path 数据库文件绝对路径。
 */
void Settings::setDbPath(const QString &path)
{
    Q_UNUSED(path);
    setValue("dbPath", QStringLiteral("data/relay.db"));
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
        const QString dbKey = meta.key.section('/', 1);
        if (meta.storage == SettingStorage::Db) {
            if (configs.contains(dbKey))
                setValue(meta.key, configs.value(dbKey));
            continue;
        }
        // INI 已有值优先；旧版主题和报告路径仅在缺失时迁移，避免启动覆盖手工配置。
        if (m_settings.contains(meta.key) && m_settings.value(meta.key).isValid())
            continue;
        const bool legacyDbSetting = meta.key == QStringLiteral("system_config/theme")
            || meta.key == QStringLiteral("system_config/report_output_dir");
        setValue(meta.key, legacyDbSetting && configs.contains(dbKey)
            ? QVariant(configs.value(dbKey)) : meta.defaultValue);
    }
    m_settings.sync();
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

/**
 * @brief 按分类查询 system_config 配置项（description, value）对。
 * @param category 配置分类标识。
 * @return 描述-值对列表。
 */
QList<QPair<QString, QString>> Settings::systemConfigByCategory(const QString &category) const
{
    return SystemConfigRepo::instance()->findByCategory(category);
}

/**
 * @brief 注入审计操作人获取函数（由 main.cpp 在登录后调用）。
 * @param provider 返回当前登录用户名的 callable。
 */
void Settings::setAuditActorProvider(std::function<QString()> provider)
{
    m_auditActorProvider = std::move(provider);
}

bool Settings::saveChanges(const QVariantMap &edits, QString *error)
{
    QVariantMap current, normalized;
    for (const auto &meta:defaultSettingMetas()) current.insert(meta.key,value(meta.key,meta.defaultValue));
    if(!SettingsValidation::normalize(edits,current,&normalized,error)) return false;
    if(normalized.isEmpty()) return true;
    QVariantMap previous; QStringList absent;
    bool hasDb=false;
    for(auto it=normalized.cbegin();it!=normalized.cend();++it) {
        if(m_settings.contains(it.key())) previous.insert(it.key(),m_settings.value(it.key()));
        else absent.append(it.key());
        for(const auto &meta:defaultSettingMetas()) if(meta.key==it.key() && meta.storage==SettingStorage::Db) hasDb=true;
    }
    // INI/SQLite不能组成跨文件原子事务；INI先同步，DB提交失败时显式补偿恢复。
    const auto restoreIni=[&] {
        for(const auto &key:absent) m_settings.remove(key);
        for(auto it=previous.cbegin();it!=previous.cend();++it) m_settings.setValue(it.key(),it.value());
        m_settings.sync();
    };
    std::unique_ptr<TransactionGuard> transaction;
    if(hasDb) {
        transaction=std::make_unique<TransactionGuard>(Database::instance());
        if(!*transaction) { if(error)*error=QStringLiteral("数据库事务无法启动，设置未保存。"); return false; }
        auto *repo=SystemConfigRepo::instance();
        const auto actor=m_auditActorProvider ? m_auditActorProvider() : QString();
        for(const auto &meta:defaultSettingMetas()) {
            if(meta.storage!=SettingStorage::Db || !normalized.contains(meta.key)) continue;
            const QString key=meta.key.section('/',1), next=normalized.value(meta.key).toString();
            const QString old=repo->value(key);
            if(!repo->setValue(key,next) || (old!=next && SystemConfigAuditRepo::criticalKeys().contains(key)
                && !SystemConfigAuditRepo::append(key,old,next,actor))) {
                if(error)*error=QStringLiteral("数据库或配置审计写入失败，设置未保存。");
                return false;
            }
        }
    }
    for(auto it=normalized.cbegin();it!=normalized.cend();++it) setValue(it.key(),it.value());
    m_settings.sync();
    if(m_settings.status()!=QSettings::NoError) {
        restoreIni();
        if(error)*error=QStringLiteral("配置文件写入失败，请检查文件权限和磁盘空间；未发布设置变更。");
        return false;
    }
    if(transaction && !transaction->commit()) {
        restoreIni();
        if(error)*error=QStringLiteral("数据库提交失败，已恢复原配置；请检查数据库与配置文件。");
        return false;
    }
    if(error)error->clear();
    return true;
}
