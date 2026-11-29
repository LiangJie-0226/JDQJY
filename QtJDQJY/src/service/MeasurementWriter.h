/** @file MeasurementWriter.h @brief 有界测量结果队列；仅提交成功后解除任务收尾屏障。 */
#ifndef MEASUREMENTWRITER_H
#define MEASUREMENTWRITER_H
#include <QObject>
#include <QHash>
#include <QList>
#include <QStringList>
#include <functional>
#include "model/MeasureRecord.h"
class QThread;
class QTimer;
class MeasurementWriteWorker;
class MeasurementWriter final : public QObject
{
    Q_OBJECT
public:
    explicit MeasurementWriter(const QString &databasePath, QObject *parent = nullptr,
                               int capacity = 4096, int batchSize = 256, int intervalMs = 20);
    ~MeasurementWriter() override;
    bool enqueue(const MeasureRecord &record);
    int pendingCount() const { return m_pending; }
    int pendingCount(const QString &task) const { return m_pendingByTask.value(task); }
    bool failed() const { return m_failed; }
    void flush();
    void afterDrained(const QString &subTaskId, std::function<void(bool)> completed);
signals:
    void writeFailed(const QString &message);
    void batchCommitted(int count);
private:
    void dispatch();
    void complete(bool ok, const QString &error);
    QThread *m_thread = nullptr;
    MeasurementWriteWorker *m_worker = nullptr;
    QTimer *m_timer = nullptr;
    QList<MeasureRecord> m_buffer;
    QList<MeasureRecord> m_inflight;
    QHash<QString, int> m_pendingByTask;
    QHash<QString, QList<std::function<void(bool)>>> m_waiters;
    int m_pending = 0;
    int m_capacity;
    int m_batchSize;
    bool m_failed = false;
};
#endif
