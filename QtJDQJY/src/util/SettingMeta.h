#ifndef SETTINGMETA_H
#define SETTINGMETA_H

#include <QString>
#include <QVariant>
#include <QStringList>

/**
 * @file SettingMeta.h
 * @brief 配置项元数据定义
 *
 * 提供单个配置项的完整描述信息，用于 SettingsView 动态生成表单。
 */

/**
 * @brief 配置项归属（决策 4C：按语义拆分真相源）
 *
 *   Ini : UI 偏好类，写 settings.ini，单机/便携友好
 *   Db  : 业务参数类，写 system_config 表，多终端可共享/审计
 */
enum class SettingStorage {
    Ini,
    Db,
};

/**
 * @brief 单个配置项的完整元数据描述
 *
 * SettingsView 据此动态生成表单控件，并按 storage 决定持久化到 INI 还是 DB。
 */
struct SettingMeta {
    QString key;           ///< 存储键名，如 "device/defaultIp"
    QString label;         ///< 界面显示标签
    QString group;         ///< 所属分组："外观" / "设备" / "测试" / "导出"
    QString type;          ///< 控件类型："line" / "spin" / "doublespin" / "combo" / "check" / "path"
    QVariant defaultValue; ///< 默认值
    QVariant min;          ///< 数值型范围最小值
    QVariant max;          ///< 数值型范围最大值
    double step = 1.0;     ///< 步进值（spin/doublespin 用）
    QStringList options;   ///< combo 选项文本列表
    QString tip;           ///< 悬停提示
    SettingStorage storage = SettingStorage::Db; ///< 归属：默认走 DB
};

/**
 * @brief 返回所有配置项的元数据列表
 * @return 静态缓存的元数据列表引用（P9：静态缓存，避免每次构造）
 */
const QList<SettingMeta> &defaultSettingMetas();

#endif
