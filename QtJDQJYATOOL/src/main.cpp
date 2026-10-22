/** @file main.cpp @brief QtJDQJYATOOL入口：仅启动波形工具主窗口 */
#include <QApplication>
#include <QFont>

#include "ui/MainWindow.h"

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("QtJDQJYATOOL"));
    QApplication::setOrganizationName(QStringLiteral("JDQJY"));

    QFont font = app.font();
    font.setFamilies({QStringLiteral("Microsoft YaHei"), QStringLiteral("SimHei")});
    app.setFont(font);

    MainWindow window;
    window.show();
    return app.exec();
}
