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
#ifdef Q_OS_WIN
#include <QAbstractNativeEventFilter>
#endif

/**
 * @class Application
 * @brief RelayTesterHost 主应用类
 *
 * 封装 QApplication，提供统一的启动配置入口。
 */
class Application : public QApplication
#ifdef Q_OS_WIN
                  , private QAbstractNativeEventFilter
#endif
{
    Q_OBJECT
public:
    /**
     * @brief 构造 Application 实例
     * @param argc 命令行参数个数引用
     * @param argv 命令行参数数组
     */
    explicit Application(int &argc, char **argv);

    /** @brief 在顶层窗口显示后同步原生标题栏主题。 */
    bool notify(QObject *receiver, QEvent *event) override;

#ifdef Q_OS_WIN
private:
    /** @brief 用主题底色填充 Windows 原生窗口的首帧背景。 */
    bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result) override;
#endif
};

#endif // APPLICATION_H
