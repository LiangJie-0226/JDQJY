/**
 * @file Logger.cpp
 * @brief 轻量级日志工具实现（控制台 + 文件双路输出）。
 *
 * 日志文件路径：<exe 目录>/logs/yyyyMMdd.log
 *   - 按日期自动分片，每天一个文件
 *   - 程序重启后追加写入同一天的文件
 *   - 使用互斥锁保证多线程安全
 *
 * 日志格式：[yyyy-MM-dd hh:mm:ss.zzz][级别][标签] 消息
 */
#include "Logger.h"
#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QMutex>
#include <QMutexLocker>
#include <fstream>
#include <filesystem>

static QMutex   s_mutex;       // 保护 s_logFilePath 及文件写入
static QString  s_logFilePath; // 当前日志文件完整路径（init 后有效）
static QString s_logDirectory;
static std::ofstream s_logStream;

/**
 * @brief 初始化日志系统：确定日志目录并生成当日日志文件路径。
 * @param logDir 日志目录路径（空则默认 <exe>/logs）。
 */
void Logger::init(const QString &logDir)
{
    QMutexLocker lock(&s_mutex);

    QString dir = logDir;
    if (dir.isEmpty()) {
        // 未指定目录时默认放到 exe 同级的 logs/
        dir = QCoreApplication::applicationDirPath() + "/logs";
    }

    QDir().mkpath(dir); // 目录不存在时自动创建

    // 文件名格式：20260427.log，同一天的日志追加到同一文件
    s_logFilePath = dir + "/" + QDateTime::currentDateTime().toString("yyyyMMdd") + ".log";
    s_logDirectory = dir;
    s_logStream.close();
    s_logStream.clear();
}

/**
 * @brief 格式化并输出一条日志（控制台 + 文件双写，互斥锁保护）。
 * @param level 日志级别（Trace/Debug/Info/Warning/Error/Fatal）。
 * @param tag   标签（建议填类名或模块名，便于过滤）。
 * @param msg   日志消息正文。
 */
void Logger::log(LogLevel level, const QString &tag, const QString &msg)
{
    const QString line = QString("[%1][%2][%3] %4")
        .arg(QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss.zzz"))
        .arg(levelString(level))
        .arg(tag)
        .arg(msg);

    QMutexLocker lock(&s_mutex);

    qDebug().noquote() << line; // 开发期在 Qt Creator 输出面板可见

    // init() 未调用时 s_logFilePath 为空，此时只输出到控制台，不崩溃
    if (!s_logFilePath.isEmpty()) {
        const QString path = s_logDirectory + "/"
            + QDateTime::currentDateTime().toString("yyyyMMdd") + ".log";
        if (path != s_logFilePath || !s_logStream.is_open()) {
            s_logStream.close();
            s_logStream.clear();
            s_logFilePath = path;
            s_logStream.open(std::filesystem::path(path.toStdWString()),
                             std::ios::out | std::ios::app | std::ios::binary);
        }
        if (s_logStream.is_open()) {
            s_logStream << line.toUtf8().constData() << '\n';
            // 保留每条日志立即可见的行为，同时复用文件句柄。
            s_logStream.flush();
        }
    }
}

/**
 * @name 各级别快捷方法
 * @brief tag 建议填类名或模块名，便于日志过滤。
 * @{
 */
void Logger::trace(const QString &tag, const QString &msg)   { log(LogLevel::Trace,   tag, msg); }
void Logger::debug(const QString &tag, const QString &msg)   { log(LogLevel::Debug,   tag, msg); }
void Logger::info(const QString &tag, const QString &msg)    { log(LogLevel::Info,    tag, msg); }
void Logger::warning(const QString &tag, const QString &msg) { log(LogLevel::Warning, tag, msg); }
void Logger::error(const QString &tag, const QString &msg)   { log(LogLevel::Error,   tag, msg); }
void Logger::fatal(const QString &tag, const QString &msg)   { log(LogLevel::Fatal,   tag, msg); }
/** @} */

/**
 * @brief 将 LogLevel 枚举转换为单字符日志级别标识。
 * @param level 日志级别枚举。
 * @return "T"/"D"/"I"/"W"/"E"/"F"/"?"。
 */
QString Logger::levelString(LogLevel level)
{
    switch (level) {
    case LogLevel::Trace:   return "T";
    case LogLevel::Debug:   return "D";
    case LogLevel::Info:    return "I";
    case LogLevel::Warning: return "W";
    case LogLevel::Error:   return "E";
    case LogLevel::Fatal:   return "F";
    }
    return "?";
}
