/**
 * @file Database.h
 * @brief 应用程序 SQLite 数据库连接管理类（单例模式）。
 *
 * 封装 Qt SQL 模块的数据库操作，提供数据库打开、关闭、SQL 执行
 * 及预处理语句准备等功能。所有持久层 Repository 均通过该类访问数据库。
 */
#ifndef DATABASE_H
#define DATABASE_H

#include <QObject>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QString>
#include <QThread>
#include <functional>

class Database : public QObject
{
    Q_OBJECT
public:
    /** @brief 创建独立命名连接，供归档读取使用。 */
    explicit Database(const QString &connectionName, QObject *parent = nullptr);
    ~Database();
    /** @brief 只读打开已存在文件；返回true表示打开成功。 */
    bool openReadOnly(const QString &path);
    /** @brief 返回当前数据库文件路径。 */
    QString filePath() const;
    /** @brief 获取 Database 单例实例。 */
    static Database *instance();
    /** @brief 在当前线程为现有仓储提供独立的只读连接。 */
    static bool withReadOnlyConnection(const QString &path, const std::function<void()> &read);

    /**
     * @brief 打开 SQLite 数据库文件。
     * @param path 数据库文件路径；若为空则默认使用应用 AppDataLocation 下的 jdqjy.db。
     * @return 打开并完成 SQLite 参数配置后返回 true，否则返回 false。
     */
    bool open(const QString &path = QString());

    /** @brief 关闭当前数据库连接。 */
    void close();

    /** @brief 判断数据库是否已打开。 */
    bool isOpen() const;

    /**
     * @brief 直接执行 SQL 语句。
     * @param sql 待执行的 SQL 字符串。
     * @return 执行后的 QSqlQuery 对象，可用于获取结果集。
     */
    QSqlQuery exec(const QString &sql);

    /**
     * @brief 创建预处理 SQL 查询对象。
     * @param sql 待预处理的 SQL 字符串（可含占位符 ?）。
     * @return 预处理后的 QSqlQuery 对象。
     */
    QSqlQuery prepare(const QString &sql);

    /** @brief 获取最近一次数据库或连接管理错误描述。 */
    QString lastError() const;

    /** @brief 开启事务（SQLite 嵌套事务不支持，由调用方保证不嵌套）。 */
    bool transaction();
    /** @brief 提交事务。 */
    bool commit();
    /** @brief 回滚事务。 */
    bool rollback();

private:
    explicit Database(QObject *parent = nullptr);

    /** @brief 检查调用线程是否与数据库连接所属线程一致。 */
    bool checkThread(const char *operation);

    /** @brief 记录最近一次错误，并统一输出持久层诊断日志。 */
    void setError(const QString &operation, const QString &detail);

    QSqlDatabase m_db;             ///< 使用命名连接保存的 Qt SQL 值类型句柄。
    QString m_connectionName;      ///< 命名连接名称，用于安全移除连接。
    QString m_lastError;           ///< 最近一次包含操作上下文的错误信息。
    QThread *m_ownerThread = nullptr; ///< SQLite 连接所属线程。
    bool m_readOnly = false;
};

#endif // DATABASE_H
