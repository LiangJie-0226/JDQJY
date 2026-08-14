/**
 * @file SettingMeta.h
 * @brief 系统设置元数据：每个设置项的类型/默认值/分组/控件类型/存储策略。
 *
 * 字段顺序经过设计：前 4 个字段（key / label / defaultValue / storage）按
 * 重要性从高到低排列且都提供常用默认值，剩余字段（group / type / min / max /
 * step / options / tip）都带默认值。这样大多数 SettingMeta 可用 4 字段 brace-init：
 *
 * @code
 * {"system_config/dbPath", "数据库文件路径",
 *  QCoreApplication::applicationDirPath() + "/data/relay.db",
 *  SettingStorage::Db}
 * @endcode
 */
#ifndef SETTINGMETA_H
#define SETTINGMETA_H

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <utility>

/**
 * @brief 设置项的存储位置策略（与 INI/DB 双源机制对应）。
 */
enum class SettingStorage {
    Db,  ///< DB 是真相源，INI 作缓存；启动时 DB→INI，保存时 INI→DB
    Ini  ///< INI 是真相源，DB 不参与
};

/**
 * @struct SettingMeta
 * @brief 单个系统设置项的元数据。
 *
 * UI 设置页根据字段反射出对应的控件（line edit / spin box / combo box 等），
 * 并根据 storage 字段把值写入 INI 或 DB。
 */
struct SettingMeta {
    /**
     * @brief 构造一个使用默认控件元数据的设置项。
     * @param settingKey INI或数据库使用的唯一键。
     * @param displayLabel 设置页面显示文本。
     * @param initialValue 设置缺失时使用的默认值。
     * @param storagePolicy 配置真相源策略。
     * @param groupName 设置页分组名称。
     * @param editorType 编辑器类型：line、spin、doublespin、combo、check或path。
     * @param minimum 数值编辑器允许的最小值。
     * @param maximum 数值编辑器允许的最大值。
     * @param increment 数值编辑器单次调整步长。
     * @param choices 下拉编辑器候选值。
     * @param helpText 设置项用途及生效条件提示。
     */
    SettingMeta(QString settingKey,
                QString displayLabel,
                QVariant initialValue,
                SettingStorage storagePolicy,
                QString groupName,
                QString editorType,
                QVariant minimum = QVariant(),
                QVariant maximum = QVariant(),
                double increment = 1.0,
                QStringList choices = {},
                QString helpText = {})
        : key(std::move(settingKey))
        , label(std::move(displayLabel))
        , defaultValue(std::move(initialValue))
        , storage(storagePolicy)
        , group(std::move(groupName))
        , type(std::move(editorType))
        , min(std::move(minimum))
        , max(std::move(maximum))
        , step(increment)
        , options(std::move(choices))
        , tip(std::move(helpText))
    {
    }

    QString        key;            ///< 存储键名（用于 INI/Db 索引）
    QString        label;          ///< 界面显示标签
    QVariant       defaultValue;   ///< 默认值
    SettingStorage storage = SettingStorage::Db; ///< 存储位置策略

    QString        group;          ///< 所属分组（数据库/通信/行为/历史…）
    QString        type = QStringLiteral("line"); ///< 控件类型：line/spin/doublespin/combo/check/path
    QVariant       min;            ///< 数值型范围最小值
    QVariant       max;            ///< 数值型范围最大值
    double         step   = 1.0;   ///< 步进值（数值控件）
    QStringList    options;        ///< comboBox 候选项
    QString        tip;            ///< 控件悬停提示
};

/**
 * @brief 获取系统全部 SettingMeta 的列表（静态定义）。
 * @return 设置元数据列表引用，列表内容在首次调用后保持不变。
 */
const QList<SettingMeta> &defaultSettingMetas();

#endif // SETTINGMETA_H
