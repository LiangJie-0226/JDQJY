/**
 * @file SystemConfigRepo.h
 * @brief system_config 表数据访问对象（单例）。
 *
 * 提供对键值对配置表的读写接口，
 * 供 Settings 启动同步及 SettingsView 保存时使用。
 */
#ifndef SYSTEMCONFIGREPO_H
#define SYSTEMCONFIGREPO_H

#include <QHash>
#include <QList>
#include <QString>

class SystemConfigRepo
{
public:
    /**
     * @brief 获取单例实例（惰性创建）。
     * @return 单例指针。
     */
    static SystemConfigRepo *instance();

    /**
     * @brief 读取 system_config 表中全部键值对。
     * @return key → value 的哈希表。
     */
    QHash<QString, QString> findAll() const;

    /**
     * @brief 按 key 读取单个配置值，未命中时返回默认值。
     * @param key          配置键名。
     * @param defaultValue 键缺失时的回退值。
     * @return 配置值字符串。
     */
    QString value(const QString &key, const QString &defaultValue = QString()) const;

    /**
     * @brief 写入单个配置键值对（INSERT OR REPLACE），并自动记录 updated_at。
     * @param key   配置键名。
     * @param value 配置值。
     * @return 写入成功返回 true。
     */
    bool setValue(const QString &key, const QString &value);

    /**
     * @brief 批量更新配置（事务内逐条 setValue）。
     * @param values 键值对哈希表。
     * @return 全部写入成功返回 true。
     */
    bool setValues(const QHash<QString, QString> &values);

    /**
     * @brief 按分类读取配置列表，返回 (label, value) 对（按 sort_order, key 排序）。
     * @param category 配置分类标识（如 "system", "network"）。
     * @return QList<QPair<QString, QString>> 每项为 (label, value)。
     */
    QList<QPair<QString, QString>> findByCategory(const QString &category) const;

private:
    SystemConfigRepo() = default;
};

#endif // SYSTEMCONFIGREPO_H
