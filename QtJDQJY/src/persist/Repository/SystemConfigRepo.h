#ifndef SYSTEMCONFIGREPO_H
#define SYSTEMCONFIGREPO_H

#include <QHash>
#include <QList>
#include <QString>

/**
 * @file SystemConfigRepo.h
 * @brief system_config 表数据访问对象（单例）。
 *
 * 提供对键值对配置表的读写接口，
 * 供 Settings 启动同步及 SettingsView 保存时使用。
 */
class SystemConfigRepo
{
public:
    /// 获取单例实例。
    static SystemConfigRepo *instance();

    /** @brief 读取表中所有配置。 */
    QHash<QString, QString> findAll() const;

    /** @brief 读取单个配置。 */
    QString value(const QString &key, const QString &defaultValue = QString()) const;

    /** @brief 更新或插入单个配置。 */
    bool setValue(const QString &key, const QString &value);

    /** @brief 批量更新配置。 */
    bool setValues(const QHash<QString, QString> &values);

    /** @brief 按分类读取配置列表（key, value, label 等按 sort_order 排序）。
     *  @return QList<QPair<QString, QString>> 每项为 (label, value)
     */
    QList<QPair<QString, QString>> findByCategory(const QString &category) const;

private:
    SystemConfigRepo() = default;
};

#endif // SYSTEMCONFIGREPO_H
