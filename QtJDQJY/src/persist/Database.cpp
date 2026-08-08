#include "Database.h"
#include <QCoreApplication>
#include <QDir>

/**
 * @file Database.cpp
 * @brief Database 类的实现，提供 SQLite 数据库连接的完整生命周期管理。
 */

Database *Database::instance()
{
    // C++11 保证静态局部变量线程安全初始化
    static Database inst;
    return &inst;
}

Database::Database(QObject *parent)
    : QObject(parent)
{
}

Database::~Database()
{
    // 析构时自动关闭数据库连接，防止资源泄漏
    close();
}

/** @brief 打开数据库连接：已打开则直接复用，否则解析路径、确保目录存在后打开 SQLite。 */
bool Database::open(const QString &path)
{
    // 若数据库已打开，直接返回成功，避免重复初始化
    if (m_db.isOpen())
        return true;

    // 确定数据库文件路径：使用传入路径，或默认应用目录下的 relay.db
    QString dbPath = path;
    if (dbPath.isEmpty())
        dbPath = QDir(QCoreApplication::applicationDirPath()).filePath("relay.db");

    // 确保数据库文件所在目录存在，不存在则自动创建
    QDir().mkpath(QFileInfo(dbPath).absolutePath());

    // 添加 SQLite 数据库驱动并设置数据库文件名
    m_db = QSqlDatabase::addDatabase("QSQLITE");
    m_db.setDatabaseName(dbPath);
    return m_db.open();
}

void Database::close()
{
    // 仅在数据库已打开状态下执行关闭，避免重复关闭异常
    if (m_db.isOpen())
        m_db.close();
}

bool Database::isOpen() const
{
    return m_db.isOpen();
}

QSqlQuery Database::exec(const QString &sql)
{
    // 基于当前数据库连接创建查询对象并立即执行
    QSqlQuery query(m_db);
    query.exec(sql);
    return query;
}

QSqlQuery Database::prepare(const QString &sql)
{
    // 基于当前数据库连接创建查询对象并预处理 SQL（支持占位符绑定）
    QSqlQuery query(m_db);
    query.prepare(sql);
    return query;
}

QString Database::lastError() const
{
    return m_db.lastError().text();
}

bool Database::transaction() { return m_db.transaction(); }
bool Database::commit()      { return m_db.commit(); }
bool Database::rollback()    { return m_db.rollback(); }
