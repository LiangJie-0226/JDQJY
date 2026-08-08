/**
 * @file Application.cpp
 * @brief 自定义应用程序类实现文件
 *
 * 实现应用级初始化逻辑：设置应用标识信息并加载默认工业深蓝主题。
 */
#include "Application.h"
#include "util/ThemeManager.h"
#include <QIcon>
#include <QFile>
#include <QCoreApplication>

/**
 * @brief 构造函数
 * @param argc 命令行参数个数引用
 * @param argv 命令行参数数组
 *
 * 初始化基类 QApplication，同时设置应用名称、组织名称，
 * 并通过 ThemeManager 加载默认主题样式。
 */
Application::Application(int &argc, char **argv)
    : QApplication(argc, argv)
{
    setApplicationName("RelayTesterHost");
    setOrganizationName("Relabo");

    // 文件优先加载图标：静态文件可替换，QRC 内嵌作备用
    const QString icoFile = QCoreApplication::applicationDirPath() + "/app.ico";
    QIcon icon = QFile::exists(icoFile) ? QIcon(icoFile) : QIcon(":/icons/app.ico");
    if (!icon.isNull())
        setWindowIcon(icon);

    // Load industrial deep-blue theme by default
    ThemeManager::instance()->loadDefaultTheme();
}
