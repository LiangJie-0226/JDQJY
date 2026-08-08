#ifndef DATABASE_H
#define DATABASE_H

#include <QObject>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QString>
#include <memory>

/**
 * @file Database.h
 * @brief 应用程序 SQLite 数据库连接管理类（单例模式）。
 *
 * 封装 Qt SQL 模块的数据库操作，提供数据库打开、关闭、SQL 执行
 * 及预处理语句准备等功能。所有持久层 Repository 均通过该类访问数据库。
 */
class Database : public QObject
{
    Q_OBJECT
public:
    /** @brief 获取 Database 单例实例。 */
    static Database *instance();

    /**
     * @brief 打开 SQLite 数据库文件。
     * @param path 数据库文件路径；若为空则默认使用应用目录下的 relay.db。
     * @return 打开成功返回 true，否则返回 false。
     */
    bool open(const QString &path);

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

    /** @brief 获取最近一次数据库错误描述。 */
    QString lastError() const;

    /** @brief 开启事务（SQLite 嵌套事务不支持，由调用方保证不嵌套）。 */
    bool transaction();
    /** @brief 提交事务。 */
    bool commit();
    /** @brief 回滚事务。 */
    bool rollback();

private:
    explicit Database(QObject *parent = nullptr);
    ~Database();

    QSqlDatabase m_db;  ///< Qt SQL 数据库连接实例
};

#endif // DATABASE_H
