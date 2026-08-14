/**
 * @file ThemeManager.h
 * @brief 主题管理器：QSS 加载与切换（嵌入资源 / 外置文件查找链）。
 *
 * 设计要点：
 *   - 单例：@c instance() 取得唯一指针，所有 UI 模块通过它切换主题。
 *   - 查找链：./resource/qss/<name>.qss → :/qss/<name>.qss，离线部署可外置。
 *   - 叠加：同名 <name>_overlay.qss 文件会自动追加，用于在不覆盖基线的前提下
 *     微调样式。
 *   - 输入：可用的主题名由初始化时填入 @c m_themes，运行期只读切换。
 */
#ifndef THEMEMANAGER_H
#define THEMEMANAGER_H

#include <QString>
#include <QStringList>
#include <QByteArray>

class QWidget;

/**
 * @class ThemeManager
 * @brief 应用主题（QSS）单例管理器。
 */
class ThemeManager
{
public:
    /**
     * @brief 获取全局唯一实例。
     * @return ThemeManager 单例指针。
     */
    static ThemeManager *instance();

    /**
     * @brief 获取当前所有可用主题的名称列表。
     * @return 主题名列表（构造时初始化，运行期不变）。
     */
    QStringList availableThemes() const;

    /**
     * @brief 获取当前已激活的主题名。
     * @return 主题名；若从未 @c loadTheme() 则返回空字符串。
     */
    QString currentTheme() const;

    /**
     * @brief 加载并应用指定主题的 QSS（base + 可选 overlay）。
     * @param name 主题名（如 "dark_industrial"）。
     * @return 加载成功返回 true；找不到 QSS 时返回 false。
     */
    bool loadTheme(const QString &name);

    /**
     * @brief 加载持久化层保存的主题（默认 "dark_industrial"）。
     *
     * 启动时调用：读取 INI/system_config 中的 theme 键，调用 @c loadTheme 应用。
     */
    void loadDefaultTheme();

private:
    /**
     * @brief 私有构造，单例模式；初始化可用主题列表。
     */
    ThemeManager() : m_themes{ QStringLiteral("dark_industrial") } {}

    /**
     * @brief 加载指定主题的 base QSS 字节流。
     * @param themeName 主题名。
     * @return QSS 字节数组；未找到时返回空。
     */
    QByteArray loadDefaultTheme(const QString &themeName);

    /**
     * @brief 加载指定主题的叠加 QSS（<name>_overlay.qss，可选）。
     * @param themeName 主题名。
     * @return 叠加 QSS 字节数组；文件不存在时返回空。
     */
    QByteArray loadOverlay(const QString &themeName) const;

    /**
     * @brief 计算指定主题在应用目录下的外置 QSS 文件路径。
     * @param themeName 主题名。
     * @return 绝对路径字符串。
     */
    QString themeFilePath(const QString &themeName) const;

    QStringList m_themes;       ///< 可用主题名列表（构造时初始化）。
    QString m_currentTheme;     ///< 当前已加载的主题名（loadTheme 成功时设置）。
};

#endif // THEMEMANAGER_H
