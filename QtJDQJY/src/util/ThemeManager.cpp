/**
 * @file ThemeManager.cpp
 * @brief ThemeManager 实现：QSS 主题加载（嵌入资源 / 外置文件查找链）。
 *
 * Author : LiangJie
 * Created: 2026-04-29
 * Updated: 2026-05-08
 *   - 查找链：./resource/qss/dark_industrial.qss → :/qss/dark_industrial.qss
 *   - 离线部署时也可直接把 qss 丢在 exe 同级 resource/qss/ 下
 */
#include "ThemeManager.h"
#include "WindowChrome.h"
#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QWidget>

/**
 * @brief 获取 ThemeManager 单例（惰性创建，构造函数中初始化主题列表）。
 * @return 单例指针。
 */
ThemeManager *ThemeManager::instance()
{
    static ThemeManager inst;
    return &inst;
}

/**
 * @brief 获取全局主题名称列表（当前只有 dark_industrial 一种主题）。
 * @return 主题名称列表。
 */
QStringList ThemeManager::availableThemes() const
{
    return m_themes;
}

/**
 * @brief 返回当前已加载的主题名称。
 * @return 主题名；若从未调用 loadTheme() 则返回空字符串。
 */
QString ThemeManager::currentTheme() const
{
    return m_currentTheme;
}

/**
 * @brief 叠加外置 QSS 文件（resource/qss/xxx_overlay.qss，若存在）后设置应用全局样式表。
 * @param themeName 主题名称（如 "dark_industrial"）。
 * @return 成功加载返回 true。
 */
bool ThemeManager::loadTheme(const QString &themeName)
{
    const auto qss = loadDefaultTheme(themeName);
    if (qss.isEmpty())
        return false;

    // 若有外置叠加 qss，拼接到后头以覆盖/定制样式
    QByteArray overlay = loadOverlay(themeName);
    QByteArray finalQss = overlay.isEmpty() ? qss : qss + "\n" + overlay;

    qApp->setStyleSheet(QString::fromUtf8(finalQss));
    m_currentTheme = themeName;
    const bool dark = themeName != QStringLiteral("light");
    const auto windows = QApplication::topLevelWidgets();
    for (QWidget *window : windows)
        WindowChrome::applyTitleBar(window, dark);
    return true;
}

/**
 * @brief 加载指定主题的 QSS 文件（查找链：外置目录 → Qt 资源）。
 * @param themeName 主题名称。
 * @return QSS 字节数组，未找到返回空。
 */
QByteArray ThemeManager::loadDefaultTheme(const QString &themeName)
{
    // 决策 9：查找链 - 外置 > Qt 资源，以方便运维人员在部署后定制样式
    const QString relativePath = QStringLiteral("resource/qss/") + themeName + QStringLiteral(".qss");

    // 1. 从 exe 同级 resource/qss/ 目录尝试
    const QString exeDir = QCoreApplication::applicationDirPath();
    const QString filePath = exeDir + QStringLiteral("/") + relativePath;
    if (QFileInfo::exists(filePath)) {
        QFile f(filePath);
        if (f.open(QIODevice::ReadOnly | QIODevice::Text))
            return f.readAll();
    }

    // 2. 回退到 Qt 资源
    const QString resPath = QStringLiteral(":/qss/") + themeName + QStringLiteral(".qss");
    QFile f(resPath);
    if (f.open(QIODevice::ReadOnly | QIODevice::Text))
        return f.readAll();

    return {};
}

/**
 * @brief 检查并加载可选的叠加样式（resource/qss/xxx_overlay.qss），不影响 default 主题。
 * @param themeName 主题名称。
 * @return 叠加 QSS 字节数组，文件不存在时返回空。
 */
QByteArray ThemeManager::loadOverlay(const QString &themeName) const
{
    const QString relativePath = QStringLiteral("resource/qss/") + themeName + QStringLiteral("_overlay.qss");
    const QString filePath = QCoreApplication::applicationDirPath() + QStringLiteral("/") + relativePath;
    if (!QFileInfo::exists(filePath))
        return {};
    QFile f(filePath);
    if (f.open(QIODevice::ReadOnly | QIODevice::Text))
        return f.readAll();
    return {};
}

/** @brief 对外暴露 QSS 文件查找路径（供设置页面显示当前主题文件位置）。 */
QString ThemeManager::themeFilePath(const QString &themeName) const
{
    const QString rp = QStringLiteral("resource/qss/") + themeName + QStringLiteral(".qss");
    return QCoreApplication::applicationDirPath() + QStringLiteral("/") + rp;
}

/**
 * @brief 启动时调用：读取持久化配置中的 theme 键并加载对应 QSS。
 *
 * 默认主题在主题名缺失时回落到 "dark_industrial"。
 */
void ThemeManager::loadDefaultTheme()
{
    const QSettings s;
    const QString name = s.value(QStringLiteral("system_config/theme"),
                                 QStringLiteral("dark_industrial")).toString();
    if (!loadTheme(name))
        loadTheme(QStringLiteral("dark_industrial"));
}
