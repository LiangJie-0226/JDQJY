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
#include "Settings.h"
#include "WindowChrome.h"
#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPalette>
#include <QWindow>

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
    // QML 和原生文件选择器以应用调色板为准，现有 QSS 继续供 Widgets 使用。
    QPalette palette = QApplication::palette();
    palette.setColor(QPalette::Window, QColor(dark ? "#0f203c" : "#edf3f8"));
    palette.setColor(QPalette::WindowText, QColor(dark ? "#eaf4ff" : "#23364b"));
    palette.setColor(QPalette::Base, QColor(dark ? "#0b1830" : "#ffffff"));
    palette.setColor(QPalette::AlternateBase, QColor(dark ? "#132646" : "#edf3f8"));
    palette.setColor(QPalette::Text, palette.windowText().color());
    palette.setColor(QPalette::Button, QColor(dark ? "#293a5e" : "#ffffff"));
    palette.setColor(QPalette::ButtonText, palette.windowText().color());
    palette.setColor(QPalette::PlaceholderText, QColor(dark ? "#a7bfda" : "#596b7e"));
    palette.setColor(QPalette::Mid, QColor(dark ? "#3d5b82" : "#b6c7d9"));
    palette.setColor(QPalette::Highlight, QColor(dark ? "#67dcec" : "#1565c0"));
    palette.setColor(QPalette::HighlightedText, QColor(dark ? "#071825" : "#ffffff"));
    palette.setColor(QPalette::Accent, palette.highlight().color());
    palette.setColor(QPalette::Disabled, QPalette::WindowText, QColor(dark ? "#93a6bd" : "#666666"));
    palette.setColor(QPalette::Disabled, QPalette::Text, palette.color(QPalette::Disabled, QPalette::WindowText));
    palette.setColor(QPalette::Disabled, QPalette::ButtonText, palette.color(QPalette::Disabled, QPalette::WindowText));
    palette.setColor(QPalette::Disabled, QPalette::Button, QColor(dark ? "#243248" : "#eeeeee"));
    QApplication::setPalette(palette);
    for (QWindow *window : QGuiApplication::topLevelWindows()) {
        if (window->isVisible())
            WindowChrome::applyTitleBar(window, dark);
    }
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
    const QString name = Settings::instance()->value(QStringLiteral("system_config/theme"),
                                      QStringLiteral("dark_industrial")).toString();
    if (!loadTheme(name))
        loadTheme(QStringLiteral("dark_industrial"));
}
