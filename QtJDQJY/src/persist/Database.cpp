/**
 * @file Database.cpp
 * @brief 应用级 SQLite 数据库连接管理（单例），负责打开/关闭 db 文件。
 */
#include "Database.h"
#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QStringList>
#include <QThread>
#include <QScopedValueRollback>
#include <QUuid>

/** @brief 数据库文件名（不含路径）。 */
static const QString kDbFile = QStringLiteral("jdqjy.db");
static const QString kConnectionName = QStringLiteral("RelayTesterHost.MainDatabase");
static thread_local Database *readConnection = nullptr;

Database::Database(QObject *parent)
    : Database(kConnectionName, parent)
{
}

Database::Database(const QString &connectionName, QObject *parent)
    : QObject(parent)
    , m_db(QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName))
    , m_connectionName(connectionName)
    , m_ownerThread(QThread::currentThread())
{
}

Database::~Database()
{
    close();
    m_db = QSqlDatabase();
    QSqlDatabase::removeDatabase(m_connectionName);
}

/**
 * @brief 获取全局唯一 Database 实例。
 * @return Database 单例指针（故意泄漏，避免 QApplication 析构后 static 析构触发 QSqlDatabase
 *          "connection is still in use" 警告或崩溃）。
 */
Database *Database::instance()
{
    if (readConnection)
        return readConnection;
    static Database *db = new Database; // NOLINT(cppcoreguidelines-owning-memory)
    return db;
}

bool Database::withReadOnlyConnection(const QString &path, const std::function<void()> &read)
{
    Database database(QUuid::createUuid().toString());
    if (!database.openReadOnly(path) || !database.transaction())
        return false;
    // 统计和分页共用一个读事务，归档或试验写入时仍得到同一份快照。
    QScopedValueRollback<Database *> scope(readConnection, &database);
    read();
    return database.commit();
}

/**
 * @brief 打开 SQLite 数据库，自动定位 db 文件路径，启用 WAL + 外键。
 * @param path     数据库文件路径；空串则默认使用 AppDataLocation/jdqjy.db。
 * @return 成功返回 true；失败时记录 lastError 并返回 false。
 */
bool Database::open(const QString &path)
{
    if (!checkThread("open"))
        return false;

    m_lastError.clear();
    QString databasePath = path;
    if (path.isEmpty()) {
        const QString directoryPath =
            QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        QDir directory(directoryPath);
        if (!directory.exists() && !directory.mkpath(QStringLiteral("."))) {
            setError(QStringLiteral("open"),
                     tr("无法创建数据库目录：%1").arg(directoryPath));
            return false;
        }
        databasePath = directory.filePath(kDbFile);
    }

    if (m_db.isOpen()) {
        if (QDir::cleanPath(m_db.databaseName()) == QDir::cleanPath(databasePath))
            return true;
        m_db.close();
    }

    m_db.setDatabaseName(databasePath);
    if (!m_db.open()) {
        setError(QStringLiteral("open"), m_db.lastError().text());
        return false;
    }

    QStringList pragmas {
        QStringLiteral("PRAGMA foreign_keys=ON"),
        QStringLiteral("PRAGMA busy_timeout=5000")
    };
    if (!m_readOnly)
        pragmas.prepend(QStringLiteral("PRAGMA journal_mode=WAL"));
    for (const QString &pragma : pragmas) {
        QSqlQuery query(m_db);
        if (!query.exec(pragma)) {
            setError(QStringLiteral("open/%1").arg(pragma), query.lastError().text());
            m_db.close();
            return false;
        }
    }

    QSqlQuery foreignKeysQuery(m_db);
    if (!foreignKeysQuery.exec(QStringLiteral("PRAGMA foreign_keys"))
        || !foreignKeysQuery.next()
        || foreignKeysQuery.value(0).toInt() != 1) {
        setError(QStringLiteral("open/foreign_keys"),
                 tr("SQLite 外键约束未成功启用"));
        m_db.close();
        return false;
    }
    if (!m_readOnly) {
        QSqlQuery catalog(m_db);
        if (!catalog.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS archive_batch ("
            "batch_id TEXT PRIMARY KEY NOT NULL,archive_path TEXT NOT NULL,"
            "sha256 TEXT NOT NULL,record_count INTEGER NOT NULL,"
            "archived_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP)"))) {
            setError(QStringLiteral("open/archive_catalog"), catalog.lastError().text());
            m_db.close();
            return false;
        }
    }
    return true;
}

bool Database::openReadOnly(const QString &path)
{
    if (!checkThread("openReadOnly") || path.isEmpty())
        return false;
    close();
    m_readOnly = true;
    m_db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
    return open(path);
}

QString Database::filePath() const
{
    return m_db.databaseName();
}

/** @brief 关闭数据库连接。 */
void Database::close()
{
    if (m_db.isValid() && m_db.isOpen())
        m_db.close();
}

/** @brief 返回数据库是否已成功打开。 */
bool Database::isOpen() const
{
    return m_db.isValid() && m_db.isOpen();
}

/** @brief 返回最后一次数据库错误文本描述。 */
QString Database::lastError() const
{
    if (!m_lastError.isEmpty())
        return m_lastError;
    return m_db.isValid() ? m_db.lastError().text() : tr("数据库连接无效");
}

/**
 * @brief 直接执行 SQL 语句并返回结果集。
 * @param sql 待执行的 SQL 字符串。
 * @return 执行后的 QSqlQuery 对象。
 */
QSqlQuery Database::exec(const QString &sql)
{
    if (!checkThread("exec") || !isOpen()) {
        if (m_lastError.isEmpty())
            setError(QStringLiteral("exec"), tr("数据库尚未打开"));
        return QSqlQuery();
    }
    QSqlQuery query(m_db);
    if (!query.exec(sql))
        setError(QStringLiteral("exec"), query.lastError().text());
    return query;
}

/**
 * @brief 创建预处理 SQL 查询对象。
 * @param sql 待预处理的 SQL 字符串（可含 ? 占位符）。
 * @return 预处理后的 QSqlQuery 对象。
 */
QSqlQuery Database::prepare(const QString &sql)
{
    if (!checkThread("prepare") || !isOpen()) {
        if (m_lastError.isEmpty())
            setError(QStringLiteral("prepare"), tr("数据库尚未打开"));
        return QSqlQuery();
    }
    QSqlQuery query(m_db);
    if (!query.prepare(sql))
        setError(QStringLiteral("prepare"), query.lastError().text());
    return query;
}

/** @brief 开启事务。 */
bool Database::transaction()
{
    if (!checkThread("transaction") || !isOpen())
        return false;
    if (!m_db.transaction()) {
        setError(QStringLiteral("transaction"), m_db.lastError().text());
        return false;
    }
    return true;
}

/** @brief 提交事务。 */
bool Database::commit()
{
    if (!checkThread("commit") || !isOpen())
        return false;
    if (!m_db.commit()) {
        setError(QStringLiteral("commit"), m_db.lastError().text());
        return false;
    }
    return true;
}

/** @brief 回滚事务。 */
bool Database::rollback()
{
    if (!checkThread("rollback") || !isOpen())
        return false;
    if (!m_db.rollback()) {
        setError(QStringLiteral("rollback"), m_db.lastError().text());
        return false;
    }
    return true;
}

bool Database::checkThread(const char *operation)
{
    if (QThread::currentThread() == m_ownerThread)
        return true;
    setError(QString::fromLatin1(operation),
             tr("SQLite 连接只能在创建它的线程中使用"));
    return false;
}

void Database::setError(const QString &operation, const QString &detail)
{
    m_lastError = tr("数据库操作“%1”失败：%2").arg(operation, detail);
    qWarning().noquote() << "[Persist]" << m_lastError;
}
