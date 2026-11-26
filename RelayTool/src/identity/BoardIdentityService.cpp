/** @file BoardIdentityService.cpp @brief 身份连接与回读事务。作者 Liangjie；创建日期：2026-10-29。 */
#include "BoardIdentityService.h"
#include <QHostAddress>
#include <limits>
#include <QtEndian>

BoardIdentityService::BoardIdentityService(QObject *parent):QObject(parent)
{
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(5000);
    connect(&m_server,&QTcpServer::newConnection,this,&BoardIdentityService::acceptConnections);
    connect(&m_timeout,&QTimer::timeout,this,[this] {
        fail(QStringLiteral("请求超时，结果未知或固件不支持；请重新读取确认"));
    });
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
    if(listening()) return;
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
    if(!m_peers.contains(m_selected)) { fail(QStringLiteral("请选择在线板卡")); return; }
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
    if(m_peers[m_selected].socket->write(bytes)!=bytes.size()) {
        fail(QStringLiteral("发送失败，结果未知；请重新读取")); return;
    }
    m_timeout.start(); emit changed();
}

void BoardIdentityService::readIdentity()
{
    if(busy()) return;
    m_readValid=false; m_identity.clear(); m_expected.clear();
    m_status=QStringLiteral("正在读取身份…"); request(0x40,Reading);
}

void BoardIdentityService::writeIdentity(const QString &sn,const QString &type,const QString &hw,const QString &date)
{
    if(busy()) return;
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
        m_peers[id].socket->write(BacpBoardIdentityCodec::pack(ack)); return;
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
