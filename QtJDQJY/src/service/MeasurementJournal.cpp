/** @file MeasurementJournal.cpp @brief 分帧校验、同步落盘和幂等恢复。 */
#include "MeasurementJournal.h"
#include "persist/Database.h"
#include "persist/Repository/MeasureRecordRepo.h"
#include "util/Logger.h"
#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QFileInfo>
#include <QSqlQuery>
#include <QSqlError>
#include <QUuid>
#ifdef Q_OS_WIN
#include <io.h>
#else
#include <unistd.h>
#include <fcntl.h>
#endif

namespace {
bool fail(QString *error, const QString &message) { if (error) *error = message; return false; }
bool synchronize(QFile &file) {
    if (!file.flush() || file.handle() < 0) return false;
#ifdef Q_OS_WIN
    return _commit(file.handle()) == 0;
#else
    return ::fsync(file.handle()) == 0;
#endif
}
bool syncDirectory(const QString &path) {
#ifdef Q_OS_WIN
    Q_UNUSED(path);
    return true; // The file itself is flushed with _commit, including its allocated metadata.
#else
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_DIRECTORY);
    if (fd < 0) return false;
    const bool ok = ::fsync(fd) == 0;
    ::close(fd); return ok;
#endif
}
QString identity(Database *db, QString *error) {
    auto q = db->exec("SELECT database_uuid,format_version FROM measurement_recovery_meta WHERE id=1");
    if (!q.next() || q.value(1).toInt() != 1 || q.value(0).toString().isEmpty()) {
        fail(error, QStringLiteral("测量恢复元数据缺失或版本不支持")); return {};
    }
    return q.value(0).toString();
}
QByteArray frame(const QByteArray &payload) {
    QByteArray bytes; QDataStream out(&bytes, QIODevice::WriteOnly); out.setVersion(QDataStream::Qt_6_0);
    out << quint32(payload.size());
    bytes += payload; bytes += QCryptographicHash::hash(payload, QCryptographicHash::Sha256);
    return bytes;
}
// 1=complete, 0=clean EOF, 2=interrupted final append, -1=corrupt/read error.
int readFrame(QFile &file, QByteArray *payload, QString *error) {
    const auto prefix = file.read(4);
    if (prefix.isEmpty() && file.atEnd()) return 0;
    if (prefix.size() != 4) return 2;
    QDataStream in(prefix); in.setVersion(QDataStream::Qt_6_0);
    quint32 size = 0; in >> size;
    if (!size || size > 65536) { fail(error, QStringLiteral("暂存帧长度损坏")); return -1; }
    *payload = file.read(size);
    const auto digest = file.read(32);
    if (payload->size() != size || digest.size() != 32) return 2;
    if (digest != QCryptographicHash::hash(*payload, QCryptographicHash::Sha256)) {
        fail(error, QStringLiteral("暂存校验失败，保留原文件，禁止自动跳过")); return -1;
    }
    return 1;
}
QByteArray serialize(const MeasureRecord &r, qint64 sequence) {
    QByteArray bytes; QDataStream s(&bytes, QIODevice::WriteOnly); s.setVersion(QDataStream::Qt_6_0);
    s << sequence << r.subTaskId() << qint32(r.templateLinkId()) << qint32(r.cycleNo())
      << qint32(r.itemBit()) << r.channel() << r.itemName() << r.unit()
      << r.minimum().has_value() << r.minimum().value_or(0)
      << r.maximum().has_value() << r.maximum().value_or(0)
      << r.value() << r.valid() << qint32(r.outcome()) << qint32(r.slot())
      << r.timestampUs() << r.faultFlags() << r.createdAt();
    return bytes;
}
bool deserialize(const QByteArray &bytes, qint64 expected, MeasureRecord *r, QString *error) {
    QDataStream s(bytes); s.setVersion(QDataStream::Qt_6_0);
    qint64 sequence; QString subTask, channel, name, unit;
    qint32 link, cycle, bit, outcome, slot; quint32 timestamp, flags;
    bool hasMin, hasMax, valid; double minimum, maximum, value; QDateTime created;
    s >> sequence >> subTask >> link >> cycle >> bit >> channel >> name >> unit
      >> hasMin >> minimum >> hasMax >> maximum >> value >> valid >> outcome >> slot
      >> timestamp >> flags >> created;
    if (s.status() != QDataStream::Ok || !s.atEnd() || sequence != expected
        || subTask.isEmpty() || cycle < 1 || bit < 0 || bit > 11 || outcome < 0 || outcome > 2 || name.isEmpty())
        return fail(error, QStringLiteral("暂存记录格式或顺序无效"));
    r->setSubTaskId(subTask); r->setTemplateLinkId(link); r->setCycleNo(cycle);
    r->setItemBit(bit); r->setChannel(channel); r->setItemName(name); r->setUnit(unit);
    if (hasMin) r->setMinimum(minimum); if (hasMax) r->setMaximum(maximum);
    r->setValue(value); r->setValid(valid); r->setOutcome(TestOutcome(outcome));
    r->setSlot(slot); r->setTimestampUs(timestamp); r->setFaultFlags(flags); r->setCreatedAt(created);
    return true;
}
bool readHeader(QFile &file, const QString &databaseId, QString *journalId, QString *error) {
    QByteArray payload;
    if (readFrame(file, &payload, error) != 1) return fail(error, QStringLiteral("暂存日志头不完整：%1").arg(file.fileName()));
    QDataStream in(payload); in.setVersion(QDataStream::Qt_6_0);
    QString magic, owner; quint32 version;
    in >> magic >> version >> owner >> *journalId;
    if (in.status() != QDataStream::Ok || !in.atEnd() || magic != QStringLiteral("JDQJY-MEASUREMENT")
        || version != 1 || owner != databaseId || journalId->isEmpty()
        || QFileInfo(file.fileName()).completeBaseName() != *journalId)
        return fail(error, QStringLiteral("暂存版本、文件身份或主库身份不匹配：%1").arg(file.fileName()));
    return true;
}
}

QString MeasurementJournal::directory(const QString &path) { return path + QStringLiteral(".pending"); }
bool MeasurementJournal::open(const QString &path, Database *database, QString *error)
{
    const auto owner = identity(database, error);
    if (owner.isEmpty()) return false;
    const auto folder = directory(path);
    if (!QDir().mkpath(folder)) return fail(error, QStringLiteral("无法创建测量暂存目录：%1").arg(folder));
    m_id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_file.setFileName(QDir(folder).filePath(m_id + QStringLiteral(".mjr")));
    if (!m_file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return fail(error, m_file.errorString());
    QByteArray header; QDataStream s(&header, QIODevice::WriteOnly); s.setVersion(QDataStream::Qt_6_0);
    s << QStringLiteral("JDQJY-MEASUREMENT") << quint32(1) << owner << m_id;
    const auto bytes = frame(header);
    if (m_file.write(bytes) != bytes.size() || !synchronize(m_file) || !syncDirectory(folder))
        return fail(error, QStringLiteral("暂存日志头同步失败：%1").arg(m_file.fileName()));
    return true;
}
bool MeasurementJournal::append(const MeasureRecord &record, QString *error)
{
    const auto bytes = frame(serialize(record, m_sequence + 1));
    if (bytes.size() > 65572 || m_file.write(bytes) != bytes.size() || !synchronize(m_file))
        return fail(error, QStringLiteral("测量暂存写入或磁盘同步失败：%1").arg(m_file.fileName()));
    ++m_sequence; return true;
}
bool MeasurementJournal::remove() { m_file.close(); return m_file.remove(); }

bool MeasurementJournal::recover(const QString &path, Database *database, qint64 *recovered, QString *error)
{
    if (recovered) *recovered = 0;
    const auto owner = identity(database, error);
    if (owner.isEmpty()) return false;
    auto full = database->exec("PRAGMA synchronous=FULL");
    if (full.lastError().isValid()) return fail(error, full.lastError().text());
    const QDir folder(directory(path));
    for (const auto &name : folder.entryList({QStringLiteral("*.mjr")}, QDir::Files, QDir::Name)) {
        QFile file(folder.filePath(name));
        if (!file.open(QIODevice::ReadOnly)) return fail(error, file.errorString());
        QString journal; if (!readHeader(file, owner, &journal, error)) return false;
        const qint64 dataOffset = file.pos();
        qint64 count = 0; bool partial = false;
        // Validate the entire log first. Do not import a valid prefix of a corrupt file.
        for (;;) {
            QByteArray payload; const int status = readFrame(file, &payload, error);
            if (status == 0) break;
            if (status == 2) { partial = true; break; }
            if (status < 0) return false;
            MeasureRecord record;
            if (!deserialize(payload, count + 1, &record, error)) return false;
            ++count;
        }
        auto q = database->prepare("SELECT last_sequence FROM measurement_ingest_checkpoint WHERE journal_id=?");
        q.addBindValue(journal);
        if (!q.exec()) return fail(error, q.lastError().text());
        const qint64 committed = q.next() ? q.value(0).toLongLong() : 0;
        q.finish();
        if (committed > count) return fail(error, QStringLiteral("暂存日志短于已提交水位，保留文件供核查"));
        file.seek(dataOffset);
        QList<MeasureRecord> batch;
        const auto save = [&](qint64 first) {
            QList<MeasureRecord *> rows;
            for (auto &row : batch) rows.append(&row);
            return MeasureRecordRepo::insertRecoverableBatch(rows, journal, first, database, error);
        };
        for (qint64 sequence = 1; sequence <= count; ++sequence) {
            QByteArray payload;
            if (readFrame(file, &payload, error) != 1) return fail(error, QStringLiteral("恢复期间暂存文件发生变化"));
            if (sequence <= committed) continue;
            MeasureRecord record; if (!deserialize(payload, sequence, &record, error)) return false;
            batch.append(record);
            if (batch.size() == 256 || sequence == count) {
                if (!save(sequence - batch.size() + 1)) return false;
                if (recovered) *recovered += batch.size();
                batch.clear();
            }
        }
        file.close();
        if (partial) {
            if (!file.rename(file.fileName() + QStringLiteral(".partial"))) return fail(error, QStringLiteral("无法保留中断尾部日志"));
            Logger::warning("MeasurementRecovery", QStringLiteral("完整记录已恢复，中断尾部保留为 .partial：%1").arg(file.fileName()));
        } else if (!file.remove()) return fail(error, QStringLiteral("恢复已提交，但无法清理暂存文件：%1").arg(file.fileName()));
    }
    return true;
}
