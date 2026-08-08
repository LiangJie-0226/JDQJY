#ifndef LOGGER_H
#define LOGGER_H

/**
 * @file Logger.h
 * @brief 日志记录器头文件
 *
 * 提供多级别日志记录接口，支持输出到控制台及按日期分片的日志文件。
 * 所有接口均为静态方法，便于全局调用。
 */

#include <QString>
#include <QDateTime>

/**
 * @brief 日志级别枚举
 *
 * 定义从低到高的日志级别：Trace < Debug < Info < Warning < Error < Fatal
 */
enum class LogLevel {
    Trace,
    Debug,
    Info,
    Warning,
    Error,
    Fatal
};

/**
 * @brief 全局日志工具类
 *
 * 负责日志系统的初始化、多级别日志输出及线程安全的日志写入。
 */
class Logger
{
public:
    /**
     * @brief 初始化日志系统
     * @param logDir 日志文件存放目录，为空时默认使用程序当前目录下的 logs 文件夹
     */
    static void init(const QString &logDir = QString());

    /**
     * @brief 记录指定级别的日志
     * @param level 日志级别
     * @param tag   日志标签（通常标识模块或类名）
     * @param msg   日志内容
     */
    static void log(LogLevel level, const QString &tag, const QString &msg);

    /** @brief 输出 Trace 级别日志 */
    static void trace(const QString &tag, const QString &msg);
    /** @brief 输出 Debug 级别日志 */
    static void debug(const QString &tag, const QString &msg);
    /** @brief 输出 Info 级别日志 */
    static void info(const QString &tag, const QString &msg);
    /** @brief 输出 Warning 级别日志 */
    static void warning(const QString &tag, const QString &msg);
    /** @brief 输出 Error 级别日志 */
    static void error(const QString &tag, const QString &msg);
    /** @brief 输出 Fatal 级别日志 */
    static void fatal(const QString &tag, const QString &msg);

private:
    Logger() = default; // 禁止外部构造，纯静态工具类

    /**
     * @brief 将日志级别转换为单字符字符串
     * @param level 日志级别
     * @return QString 对应的单字符标识（如 "T"/"D"/"I"/"W"/"E"/"F"）
     */
    static QString levelString(LogLevel level);
};

#endif // LOGGER_H
