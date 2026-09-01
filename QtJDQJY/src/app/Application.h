/**
 * @file Application.h
 * @brief 自定义应用程序类头文件
 *
 * 继承自 QApplication，在构造阶段完成应用级初始化
 * （如应用名称、组织名称、默认主题加载）。
 */
#ifndef APPLICATION_H
#define APPLICATION_H

#include <QApplication>

/**
 * @class Application
 * @brief RelayTesterHost 主应用类
 *
 * 封装 QApplication，提供统一的启动配置入口。
 */
class Application : public QApplication
{
    Q_OBJECT
public:
    /**
     * @brief 构造 Application 实例
     * @param argc 命令行参数个数引用
     * @param argv 命令行参数数组
     */
    explicit Application(int &argc, char **argv);

    /** @brief 在顶层窗口显示后同步原生标题栏主题并本地化标准按钮。 */
    bool notify(QObject *receiver, QEvent *event) override;
};

#endif // APPLICATION_H
