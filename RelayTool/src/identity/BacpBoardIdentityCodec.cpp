/** @file BacpBoardIdentityCodec.cpp @brief 身份帧与字段校验。作者 Liangjie；创建日期：2026-10-29。 */
#include "BacpBoardIdentityCodec.h"
#include <QDate>
#include <QRegularExpression>
#include <QtEndian>

quint16 BacpBoardIdentityCodec::crc16(const QByteArray &data)
{
    quint16 crc = 0xffff;
    for(char c : data) {
        crc ^= quint8(c);
        for(int i = 0; i < 8; ++i)
            crc = (crc & 1) ? quint16((crc >> 1) ^ 0xa001) : quint16(crc >> 1);
    }
    return crc;
}

QByteArray BacpBoardIdentityCodec::pack(const Frame &f)
{
    if(f.payload.size() > 4096) return {};
    QByteArray bytes(18, '\0');
    bytes[0] = char(0xba); bytes[1] = 1; bytes[2] = char(f.cmd);
    bytes[3] = char(f.protocolType); bytes[4] = char(f.workMode);
    bytes[5] = char(f.channel); bytes[6] = char(f.flags); bytes[7] = char(f.seq);
    for(int i = 0; i < qMin(8, int(f.parameters.size())); ++i) bytes[8+i] = f.parameters[i];
    qToLittleEndian<quint16>(quint16(f.payload.size()), bytes.data()+16);
    bytes += f.payload;
    const quint16 crc = crc16(bytes);
    bytes.append(char(crc & 255)); bytes.append(char(crc >> 8));
    return bytes;
}

QList<BacpBoardIdentityCodec::Frame> BacpBoardIdentityCodec::feed(const QByteArray &data)
{
    QList<Frame> result;
    // 逐字节推进，恶意长度字段也不能让接收缓存无限增长。
    for(char c : data) {
        m_buffer.append(c);
        while(!m_buffer.isEmpty()) {
            if(quint8(m_buffer[0]) != 0xba) { m_buffer.remove(0,1); continue; }
            if(m_buffer.size() < 2) break;
            if(m_buffer[1] != 1) { m_buffer.remove(0,1); continue; }
            if(m_buffer.size() < 18) break;
            const quint16 size = qFromLittleEndian<quint16>(m_buffer.constData()+16);
            if(size > 4096) { m_buffer.remove(0,1); continue; }
            const int total = 20 + size;
            if(m_buffer.size() < total) break;
            const QByteArray bytes = m_buffer.first(total);
            if(crc16(bytes.first(total-2)) != qFromLittleEndian<quint16>(bytes.constData()+total-2)) {
                m_buffer.remove(0,1); continue;
            }
            Frame f;
            f.cmd = quint8(bytes[2]); f.channel = quint8(bytes[5]);
            f.protocolType = quint8(bytes[3]); f.workMode = quint8(bytes[4]);
            f.flags = quint8(bytes[6]); f.seq = quint8(bytes[7]);
            f.parameters = bytes.mid(8,8); f.payload = bytes.mid(18,size);
            result.append(f); m_buffer.remove(0,total);
        }
    }
    return result;
}

QString BacpBoardIdentityCodec::validateFields(const QString &sn, const QString &type,
                                             const QString &hw, const QString &date)
{
    static const QRegularExpression required(QStringLiteral("^[A-Za-z0-9_.-]{1,32}$"));
    static const QRegularExpression optional(QStringLiteral("^[A-Za-z0-9_.-]{0,32}$"));
    if(!required.match(sn).hasMatch()) return QStringLiteral("SN须为1～32位字母、数字、下划线、连字符或点");
    if(!optional.match(type).hasMatch() || !optional.match(hw).hasMatch())
        return QStringLiteral("板型和硬件版本最多32位，仅支持字母、数字、下划线、连字符或点");
    if(!date.isEmpty()) {
        const QDate value = QDate::fromString(date, QStringLiteral("yyyy-MM-dd"));
        if(!value.isValid() || value.toString(QStringLiteral("yyyy-MM-dd")) != date)
            return QStringLiteral("生产日期须为空或有效的YYYY-MM-DD日期");
    }
    return {};
}

QByteArray BacpBoardIdentityCodec::encodeIdentity(const QVariantMap &id, quint16 status)
{
    QByteArray bytes(112, '\0');
    qToLittleEndian<quint16>(1, bytes.data());
    qToLittleEndian<quint16>(status, bytes.data()+2);
    qToLittleEndian<quint32>(id.value(QStringLiteral("revision")).toUInt(), bytes.data()+4);
    const QStringList names{QStringLiteral("sn"),QStringLiteral("boardType"),QStringLiteral("hardwareVersion")};
    for(int i=0;i<3;++i) {
        const QByteArray value = id.value(names[i]).toString().toLatin1().left(32);
        for(int j=0;j<value.size();++j) bytes[8+i*32+j] = value[j];
    }
    const QByteArray date = id.value(QStringLiteral("productionDate")).toString().remove('-').toLatin1().left(8);
    for(int j=0;j<date.size();++j) bytes[104+j] = date[j];
    return bytes;
}

bool BacpBoardIdentityCodec::decodeIdentity(const QByteArray &bytes, QVariantMap &id, quint16 &status)
{
    id.clear(); status = 0xffff;
    if(bytes.size()!=112 || qFromLittleEndian<quint16>(bytes.constData())!=1) return false;
    status = qFromLittleEndian<quint16>(bytes.constData()+2);
    if(status>6) return false;
    id.insert(QStringLiteral("revision"),qFromLittleEndian<quint32>(bytes.constData()+4));
    const QStringList names{QStringLiteral("sn"),QStringLiteral("boardType"),QStringLiteral("hardwareVersion")};
    for(int i=0;i<3;++i) {
        const QByteArray field = bytes.mid(8+i*32,32);
        const int zero=field.indexOf('\0');
        if(zero>=0 && field.mid(zero)!=QByteArray(32-zero,'\0')) { id.clear(); return false; }
        id.insert(names[i],QString::fromLatin1(zero<0 ? field : field.first(zero)));
    }
    const QByteArray date=bytes.mid(104,8);
    QString formatted;
    if(date!=QByteArray(8,'\0')) {
        static const QRegularExpression digits(QStringLiteral("^[0-9]{8}$"));
        const QString raw=QString::fromLatin1(date);
        if(!digits.match(raw).hasMatch()) { id.clear(); return false; }
        formatted=raw.left(4)+"-"+raw.mid(4,2)+"-"+raw.right(2);
    }
    id.insert(QStringLiteral("productionDate"),formatted);
    id.insert(QStringLiteral("written"),status==0);
    if(status==0 && !validateFields(id.value("sn").toString(),id.value("boardType").toString(),
                                   id.value("hardwareVersion").toString(),formatted).isEmpty()) { id.clear(); return false; }
    if(status==1 && (id.value("revision").toUInt()!=0 || !id.value("sn").toString().isEmpty()
       || !id.value("boardType").toString().isEmpty() || !id.value("hardwareVersion").toString().isEmpty()
       || !formatted.isEmpty())) { id.clear(); return false; }
    return true;
}
