/** @file MeasurementJournal.h @brief 同步顺序暂存及带提交水位的崩溃恢复。 */
#ifndef MEASUREMENTJOURNAL_H
#define MEASUREMENTJOURNAL_H
#include <QFile>
#include <QString>
#include "model/MeasureRecord.h"
class Database;
class MeasurementJournal final
{
public:
    bool open(const QString &databasePath, Database *database, QString *error);
    bool append(const MeasureRecord &record, QString *error);
    bool remove();
    QString id() const { return m_id; }
    QString path() const { return m_file.fileName(); }
    static QString directory(const QString &databasePath);
    // Must run with exclusive application ownership, before interrupted tasks are closed.
    static bool recover(const QString &databasePath, Database *database,
                        qint64 *recovered, QString *error);
private:
    QFile m_file;
    QString m_id;
    qint64 m_sequence = 0;
};
#endif
