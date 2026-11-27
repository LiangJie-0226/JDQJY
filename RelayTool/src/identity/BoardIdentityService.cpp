/** @file BoardIdentityService.cpp @brief 身份连接与回读事务。作者 Liangjie；创建日期：2026-10-29。 */
#include "BoardIdentityService.h"
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSerialPortInfo>
#include <limits>
#include <QtEndian>

BoardIdentityService::BoardIdentityService(QObject *parent):QObject(parent)
{
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(5000);
    connect(&m_server,&QTcpServer::newConnection,this,&BoardIdentityService::acceptConnections);
    connect(&m_serial, &QSerialPort::readyRead, this, [this] {
        const auto frames = m_serialCodec.feed(m_serial.readAll());
        for (const auto &frame : frames)
            handleNetwork(frame);
    });
    connect(&m_serial, &QSerialPort::errorOccurred, this, [this](QSerialPort::SerialPortError error) {
        if (error != QSerialPort::ResourceError || !serialOpen())
            return;
        const QString message = m_serial.errorString();
        closeSerial();
        fail(tr("串口已断开：%1。写入结果请重连后读取确认。").arg(message));
    });
    connect(&m_timeout,&QTimer::timeout,this,[this] {
        fail(QStringLiteral("请求超时，结果未知或固件不支持；请重新读取确认"));
    });
}

QStringList BoardIdentityService::serialPorts() const
{
    QStringList ports;
    for (const auto &port : QSerialPortInfo::availablePorts())
        ports.append(port.portName());
    ports.sort();
    return ports;
}

void BoardIdentityService::openSerial(const QString &port)
{
    if (serialOpen() || listening() || port.isEmpty())
        return;
    invalidate();
    m_serialCodec = {};
    m_serial.setPortName(port);
    m_serial.setBaudRate(QSerialPort::Baud115200);
    m_serial.setDataBits(QSerialPort::Data8);
    m_serial.setParity(QSerialPort::NoParity);
    m_serial.setStopBits(QSerialPort::OneStop);
    m_serial.setFlowControl(QSerialPort::NoFlowControl);
    if (!m_serial.open(QIODevice::ReadWrite)) {
        fail(tr("打开串口失败：%1").arg(m_serial.errorString()));
        return;
    }
    m_status = tr("%1 已打开，请读取网络配置").arg(port);
    emit changed();
}

void BoardIdentityService::closeSerial()
{
    const bool uncertain = m_phase == Writing || m_phase == Verifying;
    invalidate();
    if (m_serial.isOpen())
        m_serial.close();
    m_serialCodec = {};
    m_status = uncertain ? tr("已关闭串口，写入结果未知；请重新连接并读取") : tr("串口未打开");
    emit changed();
}

void BoardIdentityService::readNetwork()
{
    if (!serialOpen() || busy())
        return;
    invalidate();
    m_status = tr("正在读取网络配置…");
    request(0x42, Reading);
}

void BoardIdentityService::writeNetwork(const QString &mac, const QString &ipv4,
                                       const QString &netmask, const QString &gateway, int boardId)
{
    if (!serialOpen() || busy() || !m_readValid)
        return;
    const QString address = mac.trimmed().toUpper();
    static const QRegularExpression macPattern(QStringLiteral("^(?:[0-9A-F]{2}:){5}[0-9A-F]{2}$"));
    bool ipOk = false, maskOk = false, gatewayOk = false;
    const quint32 ip = QHostAddress(ipv4.trimmed()).toIPv4Address(&ipOk);
    const quint32 mask = QHostAddress(netmask.trimmed()).toIPv4Address(&maskOk);
    const quint32 gatewayIp = QHostAddress(gateway.trimmed()).toIPv4Address(&gatewayOk);
    const quint32 hostMask = ~mask;
    const auto hostAddress = [hostMask](quint32 addr) {
        const auto host = addr & hostMask;
        return addr > 0 && addr < 0xE0000000U && host > 0 && host < hostMask;
    };
    if (!macPattern.match(address).hasMatch() || (address.left(2).toUInt(nullptr, 16) & 1)
        || address == QStringLiteral("00:00:00:00:00:00")
        || !ipOk || !maskOk || !gatewayOk || mask == 0 || (hostMask & (hostMask + 1)) != 0
        || !hostAddress(ip) || (gatewayIp && (!hostAddress(gatewayIp) || gatewayIp == ip
                                              || (gatewayIp & mask) != (ip & mask)))
        || boardId < 1 || boardId > 8) {
        m_status = tr("请检查单播 MAC、IPv4、子网掩码、同网段网关和板号（1–8）。无网关可填 0.0.0.0。");
        emit changed();
        return;
    }
    m_expected = {{"mac", address}, {"ipv4", QHostAddress(ip).toString()},
                  {"netmask", QHostAddress(mask).toString()}, {"gateway", QHostAddress(gatewayIp).toString()},
                  {"boardId", boardId}, {"uid", m_identity.value("uid")},
                  {"revision", m_identity.value("revision")}, {"version", 1}};
    m_readValid = false;
    m_status = tr("正在写入网络配置…");
    request(0x43, Writing, QJsonDocument(QJsonObject::fromVariantMap(m_expected)).toJson(QJsonDocument::Compact));
}

// 串口网络配置沿用 BACP 数据帧，负载为版本 1 的 UTF-8 JSON 对象。
void BoardIdentityService::handleNetwork(const BacpBoardIdentityCodec::Frame &frame)
{
    if (!serialOpen() || !busy() || frame.channel != 0xff || frame.seq != m_pendingSequence
        || frame.cmd != m_pendingCommand || frame.parameters != m_pendingToken
        || frame.protocolType != 0 || frame.workMode != 0
        || (frame.flags != 2 && frame.flags != 6))
        return;
    const auto object = QJsonDocument::fromJson(frame.payload).object();
    const int result = object.value("result").toInt(-1);
    if (object.value("version").toInt(-1) == 1 && (frame.flags & 4) && result > 0) {
        switch (result) {
        case 2:
            fail(tr("板卡正在执行试验或维护。请等待结束，再读取配置后写入（错误码 2）。"));
            break;
        case 3:
            fail(tr("板卡未通过请求校验。请重新读取配置，确认板卡身份及网络参数后再试（错误码 3）。"));
            break;
        case 4:
            fail(tr("板卡 Flash 固化失败。请重新读取确认当前保存值（错误码 4）。"));
            break;
        case 5:
            fail(tr("配置修订已变化或达到上限。请重新读取配置并核对修订号（错误码 5）。"));
            break;
        default:
            fail(tr("板卡拒绝请求（错误码 %1）。请重新读取确认。").arg(result));
            break;
        }
        return;
    }
    const int revision = object.value("revision").toInt(-1);
    const int boardId = object.value("boardId").toInt(-1);
    if ((frame.flags & 4) || object.value("version").toInt(-1) != 1
        || result != 0 || revision < 0
        || object.value("uid").toString().isEmpty() || boardId < 1 || boardId > 8) {
        fail(tr("板卡应答格式不受支持，请重新读取确认。"));
        return;
    }
    const auto values = object.toVariantMap();
    for (const char *key : {"mac", "ipv4", "netmask", "gateway"}) {
        if (object.value(key).toString().isEmpty()) {
            fail(tr("板卡返回的网络配置不完整。"));
            return;
        }
    }
    if (m_phase == Writing || m_phase == Verifying) {
        for (const char *key : {"uid", "mac", "ipv4", "netmask", "gateway", "boardId"}) {
            if (values.value(key).toString() != m_expected.value(key).toString()) {
                fail(tr("板卡应答与写入配置不一致，请重新读取确认。"));
                return;
            }
        }
        if (m_phase == Writing) {
            if (revision <= m_expected.value("revision").toInt()) {
                fail(tr("板卡未确认新的配置修订，请重新读取。"));
                return;
            }
            m_expected.insert("revision", revision);
            m_status = tr("正在回读已保存配置…");
            request(0x42, Verifying);
            return;
        }
        if (revision != m_expected.value("revision").toInt()) {
            fail(tr("回读修订不一致，请重新读取确认。"));
            return;
        }
    }
    const bool verified = m_phase == Verifying;
    invalidate();
    m_identity = values;
    m_readValid = true;
    m_status = verified ? tr("已保存且回读一致，重启板卡后生效") : tr("已读取板卡保存的网络配置");
    emit changed();
    emit identityRead();
}

BoardIdentityService::~BoardIdentityService()
{
    m_server.close();
    for(auto &peer:m_peers) { peer.socket->disconnect(this); peer.socket->abort(); }
}

QVariantList BoardIdentityService::peers() const
{
    QVariantList list;
    for(auto it=m_peers.cbegin();it!=m_peers.cend();++it) {
        QVariantMap map;
        map.insert("id",it.key());
        map.insert("label",QStringLiteral("连接%1 · %2:%3").arg(it.key())
                   .arg(it->socket->peerAddress().toString()).arg(it->socket->peerPort()));
        map.insert("boardId", it->boardId);
        list.append(map);
    }
    return list;
}

void BoardIdentityService::invalidate()
{
    m_timeout.stop(); m_phase=Idle; m_pendingPeer=-1; m_pendingToken.clear();
    m_readValid=false; m_identity.clear(); m_expected.clear();
}

void BoardIdentityService::fail(const QString &message)
{
    invalidate(); m_status=message; emit changed(); emit errorOccurred(message);
}

void BoardIdentityService::startListening(int port)
{
    if(listening() || serialOpen()) return;
    if(port<1 || port>65535) { fail(QStringLiteral("监听端口须为1～65535")); return; }
    if(!m_server.listen(QHostAddress::AnyIPv4,quint16(port))) {
        fail(QStringLiteral("启动监听失败：%1").arg(m_server.errorString())); return;
    }
    m_status=QStringLiteral("监听中：0.0.0.0:%1，等待板卡连接").arg(port);
    emit changed();
}

void BoardIdentityService::stopListening()
{
    const bool uncertain=m_phase==Writing || m_phase==Verifying;
    m_server.close();
    const auto peers=m_peers; m_peers.clear();
    for(const auto &peer:peers) { peer.socket->disconnect(this); peer.socket->abort(); peer.socket->deleteLater(); }
    m_selected=-1; invalidate();
    m_status=uncertain ? QStringLiteral("已停止监听；固化结果未知，重连后请重新读取") : QStringLiteral("未监听");
    emit changed();
}

void BoardIdentityService::setSelectedPeer(int id)
{
    if(id==m_selected) return;
    if(!m_peers.contains(id)) id=-1;
    const bool uncertain=m_phase==Writing || m_phase==Verifying;
    invalidate(); m_selected=id;
    m_status=uncertain ? QStringLiteral("已切换连接，原板固化结果未知，请重新读取")
                        : QStringLiteral("请读取目标板卡身份");
    emit changed();
}

void BoardIdentityService::acceptConnections()
{
    while(m_server.hasPendingConnections()) {
        QTcpSocket *socket=m_server.nextPendingConnection();
        if(m_peers.size()>=8 || m_nextPeer==std::numeric_limits<int>::max()) {
            socket->abort(); socket->deleteLater(); continue;
        }
        socket->setReadBufferSize(16384);
        const int id=m_nextPeer++;
        m_peers.insert(id,Peer{socket,{}});
        connect(socket,&QTcpSocket::readyRead,this,[this,id] {receive(id);});
        connect(socket,&QTcpSocket::disconnected,this,[this,id,socket] {
            const bool active=id==m_selected;
            const bool uncertain=active && (m_phase==Writing || m_phase==Verifying);
            m_peers.remove(id);
            if(active) {
                invalidate(); m_selected=-1;
                m_status=uncertain ? QStringLiteral("板卡已断开，固化结果未知；重连后重新读取")
                                    : QStringLiteral("板卡已断开，请重新选择连接");
            }
            socket->deleteLater(); emit changed();
        });
        if(!busy()) m_status=QStringLiteral("板卡已连接，请选择连接并读取身份");
        emit changed();
    }
}

void BoardIdentityService::receive(int id)
{
    auto it=m_peers.find(id);
    if(it==m_peers.end()) return;
    const auto frames=it->codec.feed(it->socket->readAll());
    for(const auto &frame:frames) handle(id,frame);
}

void BoardIdentityService::request(quint8 command,Phase phase,const QByteArray &payload)
{
    if(!serialOpen() && !m_peers.contains(m_selected)) { fail(QStringLiteral("请选择在线板卡")); return; }
    if(m_transactionToken==std::numeric_limits<quint64>::max()) {
        fail(QStringLiteral("事务标识已耗尽，请重启工具")); return;
    }
    BacpBoardIdentityCodec::Frame frame;
    frame.cmd=command; frame.flags=1; frame.seq=++m_sequence; frame.payload=payload;
    // BACP的8位seq会回绕，独立令牌防止旧应答授权新的身份写入。
    qToLittleEndian<quint64>(++m_transactionToken,frame.parameters.data());
    m_pendingToken=frame.parameters;
    const QByteArray bytes=BacpBoardIdentityCodec::pack(frame);
    m_pendingPeer=m_selected; m_pendingSequence=frame.seq; m_pendingCommand=quint8(command|0x80);
    m_phase=phase;
    const qint64 written = serialOpen() ? m_serial.write(bytes) : m_peers[m_selected].socket->write(bytes);
    if(written!=bytes.size()) {
        fail(QStringLiteral("发送失败，结果未知；请重新读取")); return;
    }
    m_timeout.start(); emit changed();
}

void BoardIdentityService::readIdentity()
{
    if(busy() || serialOpen()) return;
    m_readValid=false; m_identity.clear(); m_expected.clear();
    m_status=QStringLiteral("正在读取身份…"); request(0x40,Reading);
}

void BoardIdentityService::writeIdentity(const QString &sn,const QString &type,const QString &hw,const QString &date)
{
    if(busy() || serialOpen()) return;
    if(!m_readValid) { fail(QStringLiteral("请先读取当前连接的身份")); return; }
    const QString error=BacpBoardIdentityCodec::validateFields(sn,type,hw,date);
    if(!error.isEmpty()) { m_status=error; emit changed(); emit errorOccurred(error); return; }
    m_expected={{"sn",sn},{"boardType",type},{"hardwareVersion",hw},{"productionDate",date},
                {"revision",m_identity.value("revision")}};
    m_status=QStringLiteral("正在等待板卡固化…"); m_readValid=false;
    request(0x41,Writing,BacpBoardIdentityCodec::encodeIdentity(m_expected));
}

void BoardIdentityService::handle(int id,const BacpBoardIdentityCodec::Frame &frame)
{
    if(!m_peers.contains(id) || frame.channel!=0xff) return;
    if(frame.cmd==0x10 && frame.flags==1 && frame.payload.isEmpty()) {
        auto ack=frame; ack.cmd=0x11; ack.flags=2;
        auto &peer = m_peers[id];
        peer.socket->write(BacpBoardIdentityCodec::pack(ack));
        const int boardId = quint8(frame.parameters.at(0));
        if (boardId >= 1 && boardId <= 8 && peer.boardId != boardId) {
            peer.boardId = boardId;
            emit changed();
        }
        return;
    }
    if(!busy() || id!=m_pendingPeer || id!=m_selected || frame.seq!=m_pendingSequence
       || frame.cmd!=m_pendingCommand || frame.parameters!=m_pendingToken
       || frame.protocolType!=0 || frame.workMode!=0
       || (frame.flags!=2 && frame.flags!=6)) return;
    QVariantMap decoded; quint16 result;
    if(!BacpBoardIdentityCodec::decodeIdentity(frame.payload,decoded,result)) {
        fail(QStringLiteral("身份响应格式或字段非法，请确认固件协议版本")); return;
    }
    m_timeout.stop();
    if(result>1 || (frame.flags&4)) {
        const QStringList errors{QStringLiteral("成功"),QStringLiteral("未写入"),QStringLiteral("板卡忙"),
            QStringLiteral("参数非法"),QStringLiteral("存储失败"),QStringLiteral("修订冲突，请重新读取"),QStringLiteral("版本不支持")};
        fail(QStringLiteral("板卡拒绝请求：%1").arg(errors.value(result,QStringLiteral("错误应答")))); return;
    }
    if(m_phase==Writing) {
        if(result!=0) { fail(QStringLiteral("固化未成功，请重新读取确认")); return; }
        m_expected.insert(QStringLiteral("committedRevision"),decoded.value("revision"));
        m_status=QStringLiteral("板卡已应答，正在回读核对…"); request(0x40,Verifying); return;
    }
    if(m_phase==Verifying) {
        bool matches=result==0 && decoded.value("revision")==m_expected.value("committedRevision");
        for(const QString &key:{QStringLiteral("sn"),QStringLiteral("boardType"),QStringLiteral("hardwareVersion"),QStringLiteral("productionDate")})
            matches=matches && decoded.value(key)==m_expected.value(key);
        if(!matches) { fail(QStringLiteral("固化回读不一致，请重新读取并核对板卡")); return; }
        m_status=QStringLiteral("已固化，回读一致");
    } else m_status=result==1 ? QStringLiteral("板卡尚未写入身份") : QStringLiteral("身份读取成功");
    m_phase=Idle; m_pendingPeer=-1; m_pendingToken.clear();
    m_identity=decoded; m_readValid=true; m_expected.clear();
    emit changed(); emit identityRead();
}
