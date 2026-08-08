#include "ThemeManager.h"
#include "Settings.h"
#include <QApplication>
#include <QFile>
#include <QDir>
#include <QDebug>

/**
 * @file ThemeManager.cpp
 * @brief 主题管理器实现文件
 *
 * 实现主题加载逻辑：优先从应用目录下 qss 文件夹读取（便于用户自定义），
 * 若本地文件不存在则回退到 Qt 资源系统中的内置主题。
 */

ThemeManager *ThemeManager::instance()
{
    // C++11 静态局部变量保证线程安全的单例初始化
    static ThemeManager inst;
    return &inst;
}

QStringList ThemeManager::availableThemes() const
{
    // 返回内置支持的主题名称列表
    return QStringList() << "dark_industrial" << "light";
}

QString ThemeManager::currentTheme() const
{
    // 从配置中读取上次使用的主题，默认使用 dark_industrial
    return Settings::instance()->value("system_config/theme", "dark_industrial").toString();
}

void ThemeManager::loadTheme(const QString &name)
{
    // 优先尝试从应用目录下的 qss 文件夹加载（允许用户自定义主题）
    QString path = themeFilePath(name);
    QFile f(path);
    if (!f.exists()) {
        // 本地文件不存在时，回退到 Qt 内置资源路径
        path = ":/qss/" + name + ".qss";
        f.setFileName(path);
    }

    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        // 读取 QSS 内容并设置为全局样式表
        QString qss = QString::fromUtf8(f.readAll());
        qApp->setStyleSheet(qss);
        // 保存当前主题到配置
        Settings::instance()->setValue("system_config/theme", name);
        qDebug() << "Theme loaded:" << name;
    } else {
        qWarning() << "Failed to load theme:" << path;
    }
}

void ThemeManager::loadDefaultTheme()
{
    // 加载当前配置中保存的主题（若未保存则使用默认主题）
    loadTheme(currentTheme());
}

QString ThemeManager::themeFilePath(const QString &name) const
{
    // 构建应用目录下 qss 子文件夹中的主题文件路径
    return QApplication::applicationDirPath() + "/qss/" + name + ".qss";
}
