/** @file MeasurementWriter.cpp @brief 单写线程、短事务批量提交及任务提交屏障。 */
#include "MeasurementWriter.h"
#include "persist/Database.h"
#include "persist/Repository/MeasureRecordRepo.h"
#include "util/Logger.h"
#include <QThread>
#include <QTimer>
#include <QUuid>
#include <memory>
#include <utility>

class MeasurementWriteWorker final : public QObject
{
    Q_OBJECT
public:
    explicit MeasurementWriteWorker(QString path) : m_path(std::move(path)) {}
    void write(QList<MeasureRecord> records) {
        if (m_failed) { emit finished(false, QStringLiteral("测量写入已因先前错误停止")); return; }
        if (m_path.isEmpty()) { fail(QStringLiteral("主库路径为空，拒绝测量写入")); return; }
        if (!m_database) {
            m_database = std::make_unique<Database>(QUuid::createUuid().toString());
            if (!m_database->open(m_path)) {
                fail(m_database->lastError()); return;
            }
        }
        QList<MeasureRecord *> pointers;
        pointers.reserve(records.size());
        for (auto &record : records) pointers.append(&record);
        if (!MeasureRecordRepo::insertBatch(pointers, m_database.get())) {
            fail(QStringLiteral("测量批次提交失败（%1 条），已回滚；请检查磁盘空间和数据库日志").arg(records.size())); return;
        }
        emit finished(true, {});
    }
signals:
    void finished(bool ok, const QString &error);
private:
    void fail(const QString &error) {
        m_failed = true;
        Logger::error(QStringLiteral("MeasurementWriter"), error);
        emit finished(false, error);
    }
    QString m_path;
    std::unique_ptr<Database> m_database;
    bool m_failed = false;
};

MeasurementWriter::MeasurementWriter(const QString &path, QObject *parent,
                                     int capacity, int batchSize, int intervalMs)
    : QObject(parent), m_thread(new QThread(this)), m_worker(new MeasurementWriteWorker(path)),
      m_timer(new QTimer(this)), m_capacity(qMax(1, capacity)),
      m_batchSize(qBound(1, batchSize, qMax(1, capacity)))
{
    m_worker->moveToThread(m_thread);
    connect(m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_worker, &MeasurementWriteWorker::finished, this, &MeasurementWriter::complete);
    m_timer->setSingleShot(true);
    m_timer->setInterval(qMax(0, intervalMs));
    connect(m_timer, &QTimer::timeout, this, &MeasurementWriter::dispatch);
    m_thread->start();
}

MeasurementWriter::~MeasurementWriter()
{
    m_timer->stop();
    // Join the in-flight write and drain the tail without depending on GUI event delivery.
    // The worker refuses any further write after an earlier transaction failed.
    const auto tail = std::move(m_buffer);
    QMetaObject::invokeMethod(m_worker, [worker = m_worker, tail] {
        if (!tail.isEmpty()) worker->write(tail);
    }, Qt::BlockingQueuedConnection);
    m_thread->quit();
    m_thread->wait();
    if (m_failed) Logger::error(QStringLiteral("MeasurementWriter"),
        QStringLiteral("退出时仍有未持久化的测量结果，失败批次未被标记为通过"));
}

bool MeasurementWriter::enqueue(const MeasureRecord &record)
{
    if (m_failed || m_pending >= m_capacity) return false;
    m_buffer.append(record);
    ++m_pending;
    ++m_pendingByTask[record.subTaskId()];
    if (m_buffer.size() >= m_batchSize) dispatch();
    else if (!m_timer->isActive()) m_timer->start();
    return true;
}

void MeasurementWriter::flush() { m_timer->stop(); dispatch(); }

void MeasurementWriter::afterDrained(const QString &task, std::function<void(bool)> completed)
{
    if (m_failed) { completed(false); return; }
    if (m_pendingByTask.value(task) == 0) { completed(true); return; }
    m_waiters[task].append(std::move(completed));
    flush();
}

void MeasurementWriter::dispatch()
{
    if (m_failed || !m_inflight.isEmpty() || m_buffer.isEmpty()) return;
    const auto count = qMin(m_batchSize, int(m_buffer.size()));
    m_inflight = m_buffer.mid(0, count);
    m_buffer.remove(0, count);
    QMetaObject::invokeMethod(m_worker, [worker = m_worker, batch = m_inflight] { worker->write(batch); });
}

void MeasurementWriter::complete(bool ok, const QString &error)
{
    if (!ok) {
        m_failed = true;
        m_timer->stop();
        const auto waiters = std::move(m_waiters);
        m_waiters.clear();
        emit writeFailed(error);
        for (const auto &callbacks : waiters) for (const auto &callback : callbacks) callback(false);
        return;
    }
    const int count = m_inflight.size();
    QStringList drained;
    for (const auto &record : std::as_const(m_inflight)) {
        auto it = m_pendingByTask.find(record.subTaskId());
        if (--it.value() == 0) { drained.append(it.key()); m_pendingByTask.erase(it); }
    }
    m_pending -= count;
    m_inflight.clear();
    emit batchCommitted(count);
    for (const auto &task : drained) {
        const auto callbacks = m_waiters.take(task);
        for (const auto &callback : callbacks) callback(true);
    }
    dispatch();
}
#include "MeasurementWriter.moc"
