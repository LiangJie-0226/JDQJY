/**
 * @file Application.cpp
 * @brief 自定义应用程序类实现文件
 *
 * 实现应用级初始化逻辑：设置应用标识信息并加载默认工业深蓝主题。
 */
#include "Application.h"
#include "util/ThemeManager.h"
#include "util/WindowChrome.h"
#include <QAbstractButton>
#include <QIcon>
#include <QFile>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QEvent>
#include <QWidget>

namespace {

/** @brief 仅替换Qt默认英文标准按钮，不覆盖页面已设置的中文业务文案。 */
void localizeStandardButtons(QWidget *window)
{
    if (!window)
        return;
    const QHash<QString, QString> translations = {
        {QStringLiteral("OK"), QStringLiteral("确定")},
        {QStringLiteral("Save"), QStringLiteral("保存")},
        {QStringLiteral("Cancel"), QStringLiteral("取消")},
        {QStringLiteral("Close"), QStringLiteral("关闭")},
        {QStringLiteral("Yes"), QStringLiteral("是")},
        {QStringLiteral("No"), QStringLiteral("否")},
        {QStringLiteral("Apply"), QStringLiteral("应用")},
        {QStringLiteral("Reset"), QStringLiteral("重置")},
        {QStringLiteral("Open"), QStringLiteral("打开")},
        {QStringLiteral("Help"), QStringLiteral("帮助")},
        {QStringLiteral("Retry"), QStringLiteral("重试")},
        {QStringLiteral("Abort"), QStringLiteral("中止")},
        {QStringLiteral("Ignore"), QStringLiteral("忽略")}
    };
    const auto boxes = window->findChildren<QDialogButtonBox *>();
    for (QDialogButtonBox *box : boxes) {
        const auto buttons = box->buttons();
        for (QAbstractButton *button : buttons) {
            QString key = button->text();
            key.remove(QLatin1Char('&'));
            if (translations.contains(key))
                button->setText(translations.value(key));
        }
    }
}

} // namespace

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

bool Application::notify(QObject *receiver, QEvent *event)
{
    const bool handled = QApplication::notify(receiver, event);
    if (event && event->type() == QEvent::Show) {
        auto *widget = qobject_cast<QWidget *>(receiver);
        if (widget && widget->isWindow()) {
            const bool dark = ThemeManager::instance()->currentTheme()
                              != QStringLiteral("light");
            WindowChrome::applyTitleBar(widget, dark);
            localizeStandardButtons(widget);
        }
    }
    return handled;
}
