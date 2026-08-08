#ifndef THEMEMANAGER_H
#define THEMEMANAGER_H

/**
 * @file ThemeManager.h
 * @brief 主题管理器头文件
 *
 * 提供应用程序界面主题的统一管理接口，支持获取可用主题列表、
 * 切换主题及加载默认主题功能。
 */

#include <QString>
#include <QStringList>

/**
 * @brief 主题管理单例类
 *
 * 负责管理 QSS（Qt StyleSheet）主题文件的加载与切换，
 * 支持从本地文件系统或 Qt 资源文件系统中加载主题样式。
 */
class ThemeManager
{
public:
    /**
     * @brief 获取 ThemeManager 单例实例
     * @return ThemeManager* 全局唯一实例指针
     */
    static ThemeManager *instance();

    /**
     * @brief 获取所有可用主题名称列表
     * @return QStringList 主题名称列表
     */
    QStringList availableThemes() const;

    /**
     * @brief 获取当前正在使用的主题名称
     * @return QString 主题名称（默认返回 dark_industrial）
     */
    QString currentTheme() const;

    /**
     * @brief 加载指定名称的主题
     * @param name 主题名称（如 dark_industrial、light）
     *
     * 优先从应用目录下的 qss 文件夹加载，若不存在则回退到内置资源文件(:/qss/)。
     */
    void loadTheme(const QString &name);

    /** @brief 加载当前保存的默认主题 */
    void loadDefaultTheme();

private:
    ThemeManager() = default; // 私有构造，单例模式

    /**
     * @brief 获取指定主题在应用目录下的完整文件路径
     * @param name 主题名称
     * @return QString QSS 文件路径
     */
    QString themeFilePath(const QString &name) const;
};

#endif // THEMEMANAGER_H
