#ifndef SETTINGS_H
#define SETTINGS_H

/**
 * @file Settings.h
 * @brief 应用程序配置管理头文件
 *
 * 提供基于单例模式的配置读写接口，底层使用 Qt QSettings 存储 INI 格式配置。
 */

#include <QSettings>
#include <QVariant>
#include <QString>
#include <QList>
#include <QPair>
#include <functional>

/**
 * @brief 配置管理单例类
 *
 * 封装 QSettings，提供键值对形式的通用读写方法，
 * 以及数据库路径、设备 IP、串口等常用配置的便捷访问接口。
 */
class Settings
{
public:
    /**
     * @brief 获取 Settings 单例实例
     * @return Settings* 全局唯一实例指针
     */
    static Settings *instance();

    /**
     * @brief 读取配置值
     * @param key          配置键名
     * @param defaultValue 默认值（当键不存在时返回此值）
     * @return QVariant 配置值
     */
    QVariant value(const QString &key, const QVariant &defaultValue = QVariant()) const;

    /**
     * @brief 写入配置值
     * @param key   配置键名
     * @param value 配置值
     */
    void setValue(const QString &key, const QVariant &value);

    /** @brief 获取数据库文件路径，默认当前目录下的 relay.db */
    QString dbPath() const;
    /** @brief 设置数据库文件路径 */
    void setDbPath(const QString &path);

    // ===== 外观（system_config 表同步） =====
    /** @brief 获取当前主题名称，默认 dark_industrial */
    QString theme() const { return value("system_config/theme", "dark_industrial").toString(); }
    /** @brief 设置主题名称 */
    void setTheme(const QString &theme) { setValue("system_config/theme", theme); }

    // ===== 设备 =====
    /** @brief 获取Qt TCP服务端监听端口，默认6000。 */
    int devicePort() const { return value("device/port", 6000).toInt(); }
    /** @brief 设置Qt TCP服务端监听端口。 */
    void setDevicePort(int port) { setValue("device/port", port); }

    // ===== 程控电源 =====
    /**
     * @brief 获取指定卡槽独立程控电源的串口名称。
     * @param slot 零基卡槽编号，合法范围为0～7。
     * @return 卡槽专属串口；卡槽1兼容旧版power_supply/portName配置。
     */
    QString powerSupplyPortName(int slot) const
    {
        const QString legacyPort = value("power_supply/portName", "COM9").toString();
        const QString defaultPort = slot == 0 ? legacyPort : QString();
        return value(QString("power_supply/slot%1/portName").arg(slot + 1),
                     defaultPort).toString();
    }
    /** @brief 获取程控电源波特率，默认9600。 */
    int powerSupplyBaudRate() const { return value("power_supply/baudRate", 9600).toInt(); }
    /** @brief 获取程控电源电流范围，单位A。 */
    double powerSupplyCurrentRangeA() const { return value("power_supply/currentRangeA", 1.5).toDouble(); }
    /** @brief 获取目标电压稳定判定容差，单位V。 */
    double powerSupplyVoltageToleranceV() const { return value("power_supply/voltageToleranceV", 0.05).toDouble(); }
    /** @brief 获取等待目标电压的超时时间，单位ms。 */
    int powerSupplyReadyTimeoutMs() const { return value("power_supply/readyTimeoutMs", 10000).toInt(); }
    /** @brief 获取实测电压轮询周期，单位ms。 */
    int powerSupplyPollIntervalMs() const { return value("power_supply/pollIntervalMs", 200).toInt(); }
    /** @brief 获取连续稳定样本数。 */
    int powerSupplyStableSamples() const { return value("power_supply/stableSamples", 3).toInt(); }

    // ===== 导出（system_config 表同步） =====
    /** @brief 获取报告输出目录 */
    QString reportOutputDir() const { return value("system_config/report_output_dir").toString(); }
    /** @brief 设置报告输出目录 */
    void setReportOutputDir(const QString &dir) { setValue("system_config/report_output_dir", dir); }

    /** @brief 获取报告抬头公司名称，默认"继电器智能校验装置" */
    QString reportCompanyName() const { return value("report/companyName", "继电器智能校验装置").toString(); }
    /** @brief 设置报告抬头公司名称 */
    void setReportCompanyName(const QString &name) { setValue("report/companyName", name); }

    // ===== system_config 表双向同步 =====
    /** @brief 启动时从数据库 system_config 表读取并写入 INI */
    void syncSystemConfigFromDb();
    /** @brief 保存时将 INI 中 system_config 相关项写回数据库 */
    void syncSystemConfigToDb();

    /** @brief 按分类读取 system_config 静态配置（每项为 label/value），供「关于」页展示 */
    QList<QPair<QString, QString>> systemConfigByCategory(const QString &category) const;

    // ===== 审计操作人注入（依赖倒置：util 不反向依赖 service） =====
    /** @brief 设置审计操作人提供者，由应用装配层（main.cpp）在启动时注入 */
    void setAuditActorProvider(std::function<QString()> provider);

private:
    Settings(); // 私有构造，单例模式
    QSettings m_settings;
    std::function<QString()> m_auditActorProvider; ///< 审计操作人提供者（未注入时审计 actor 为空）
};

#endif // SETTINGS_H
