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

    /** @brief 获取上一次使用的串口名称 */
    QString lastSerialPort() const;
    /** @brief 设置上一次使用的串口名称 */
    void setLastSerialPort(const QString &port);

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

    // ===== 测试 =====
    /** @brief 获取默认测试轮次，默认 3 */
    int testDefaultRounds() const { return value("test/defaultRounds", 3).toInt(); }
    /** @brief 设置默认测试轮次 */
    void setTestDefaultRounds(int rounds) { setValue("test/defaultRounds", rounds); }

    /** @brief 获取插入后是否自动识别，默认 true */
    bool testAutoIdentify() const { return value("test/autoIdentify", true).toBool(); }
    /** @brief 设置插入后是否自动识别 */
    void setTestAutoIdentify(bool enabled) { setValue("test/autoIdentify", enabled); }

    /** @brief 获取升压步进电压(V)，默认 0.05 */
    double testSweepStepV() const { return value("test/sweepStepV", 0.05).toDouble(); }
    /** @brief 设置升压步进电压(V) */
    void setTestSweepStepV(double v) { setValue("test/sweepStepV", v); }

    /** @brief 获取过流保护电流(A)，默认 1.20 */
    double testProtectCurrentA() const { return value("test/protectCurrentA", 1.20).toDouble(); }
    /** @brief 设置过流保护电流(A) */
    void setTestProtectCurrentA(double a) { setValue("test/protectCurrentA", a); }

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
