/** @file tst_identity.cpp @brief 身份协议与真实TCP回环验证。作者 Liangjie；创建日期：2026-10-29。 */
#include <QtTest>
#include <QTcpSocket>
#include <QTcpServer>
#include "BacpBoardIdentityCodec.h"
#include "BoardIdentityService.h"
using Codec = BacpBoardIdentityCodec;
class IdentityTest : public QObject {
    Q_OBJECT
private slots:
    void fields() {
        QVERIFY(Codec::validateFields("SN-001", "GD32", "V1.0", "2024-02-29").isEmpty());
        QVERIFY(!Codec::validateFields("", "", "", "").isEmpty());
        QVERIFY(!Codec::validateFields(QString(33, 'A'), "", "", "").isEmpty());
        QVERIFY(!Codec::validateFields("SN", "", "", "2023-02-29").isEmpty());
        QVERIFY(!Codec::validateFields("SN 空格", "", "", "").isEmpty());
    }
    void framing() {
        Codec c; Codec::Frame f; f.cmd=0x40; f.seq=17; f.flags=1;
        auto data=Codec::pack(f);
        QCOMPARE(data.size(),20);
        QVERIFY(c.feed(data.left(8)).isEmpty());
        auto frames=c.feed(data.mid(8)+data);
        QCOMPARE(frames.size(),2); QCOMPARE(frames[0].seq,quint8(17));
        auto bad=data; bad[19]=char(bad[19]^1);
        QCOMPARE(c.feed(bad+data).size(),1);
        QVERIFY(c.feed(QByteArray(100000,'x')).isEmpty());
        QCOMPARE(c.feed(data).size(),1);
    }
    void identityRoundtrip() {
        QVariantMap value{{"sn","SN-42"},{"boardType","GD32"},{"hardwareVersion","V1"},{"productionDate","2026-10-29"},{"revision",42}};
        auto bytes=Codec::encodeIdentity(value); QCOMPARE(bytes.size(),112);
        QVariantMap out; quint16 status=99;
        QVERIFY(Codec::decodeIdentity(bytes,out,status)); QCOMPARE(status,quint16(0));
        for(auto key:{"sn","boardType","hardwareVersion","productionDate"}) QCOMPARE(out.value(key).toString(),value.value(key).toString());
        QCOMPARE(out.value("revision").toUInt(),42u);
        QVERIFY(!Codec::decodeIdentity(bytes.left(111),out,status));
        bytes[0]=2; QVERIFY(!Codec::decodeIdentity(bytes,out,status));
    }
    void manualListen() {
        BoardIdentityService service;
        QVERIFY(!service.property("listening").toBool());
        QTcpServer occupied; QVERIFY(occupied.listen(QHostAddress::AnyIPv4,0));
        service.startListening(occupied.serverPort());
        QVERIFY(!service.property("listening").toBool());
        auto port=occupied.serverPort(); occupied.close();
        service.startListening(port); QVERIFY(service.property("listening").toBool());
        QTcpSocket board; board.connectToHost(QHostAddress::LocalHost,port);
        QTRY_COMPARE(service.property("peers").toList().size(),1);
        Codec::Frame hb; hb.cmd=0x10; hb.flags=1; hb.seq=33;
        board.write(Codec::pack(hb));
        QTRY_VERIFY(board.bytesAvailable()>0);
        Codec parser; auto frames=parser.feed(board.readAll());
        QCOMPARE(frames.size(),1); QCOMPARE(frames[0].cmd,quint8(0x11)); QCOMPARE(frames[0].seq,quint8(33));
        const int peer=service.property("peers").toList().first().toMap().value("id").toInt();
        service.setProperty("selectedPeer",peer);
        service.readIdentity();
        QTRY_VERIFY(board.bytesAvailable()>0);
        auto request=parser.feed(board.readAll()); QCOMPARE(request.size(),1);
        QCOMPARE(request[0].cmd,quint8(0x40));
        Codec::Frame reply; reply.cmd=0xc0; reply.flags=2; reply.seq=request[0].seq; reply.parameters=request[0].parameters;
        reply.payload=Codec::encodeIdentity({},1);
        reply.seq++;
        board.write(Codec::pack(reply));
        QTest::qWait(30); QVERIFY(!service.property("readValid").toBool());
        reply.seq--;
        const auto token=reply.parameters;
        reply.parameters[0]=char(reply.parameters[0]^1);
        board.write(Codec::pack(reply));
        QTest::qWait(30); QVERIFY(!service.property("readValid").toBool());
        reply.parameters=token;
        reply.workMode=1;
        board.write(Codec::pack(reply));
        QTest::qWait(30); QVERIFY(!service.property("readValid").toBool());
        reply.workMode=0;
        board.write(Codec::pack(reply));
        QTRY_VERIFY(service.property("readValid").toBool());
        service.writeIdentity("SN-NEW","GD32","V1","2026-10-29");
        QTRY_VERIFY(board.bytesAvailable()>0);
        request=parser.feed(board.readAll()); QCOMPARE(request.size(),1);
        QCOMPARE(request[0].cmd,quint8(0x41));
        QVariantMap saved{{"sn","SN-NEW"},{"boardType","GD32"},{"hardwareVersion","V1"},{"productionDate","2026-10-29"},{"revision",1}};
        reply.cmd=0xc1; reply.seq=request[0].seq; reply.parameters=request[0].parameters; reply.payload=Codec::encodeIdentity(saved);
        board.write(Codec::pack(reply));
        QTRY_VERIFY(board.bytesAvailable()>0);
        request=parser.feed(board.readAll()); QCOMPARE(request.size(),1); QCOMPARE(request[0].cmd,quint8(0x40));
        reply.cmd=0xc0; reply.seq=request[0].seq; reply.parameters=request[0].parameters; board.write(Codec::pack(reply));
        QTRY_VERIFY(!service.property("busy").toBool());
        QVERIFY(service.property("readValid").toBool());
        QCOMPARE(service.property("identity").toMap().value("sn").toString(),QString("SN-NEW"));
        service.writeIdentity("SN-OTHER","GD32","V1","");
        QTRY_VERIFY(board.bytesAvailable()>0);
        request=parser.feed(board.readAll()); QCOMPARE(request.size(),1);
        reply.cmd=0xc1; reply.seq=request[0].seq; reply.parameters=request[0].parameters; board.write(Codec::pack(reply));
        QTRY_VERIFY(board.bytesAvailable()>0);
        request=parser.feed(board.readAll()); QCOMPARE(request.size(),1);
        reply.cmd=0xc0; reply.seq=request[0].seq; reply.parameters=request[0].parameters; board.write(Codec::pack(reply));
        QTRY_VERIFY(!service.property("busy").toBool());
        QVERIFY(!service.property("readValid").toBool());
        service.readIdentity();
        QTRY_VERIFY(board.bytesAvailable()>0);
        board.readAll();
        QVERIFY(service.property("busy").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(!service.property("busy").toBool(),6500);
        QVERIFY(!service.property("readValid").toBool());
        service.readIdentity();
        QTRY_VERIFY(board.bytesAvailable()>0);
        request=parser.feed(board.readAll()); QCOMPARE(request.size(),1);
        QTcpSocket other; other.connectToHost(QHostAddress::LocalHost,port);
        QTRY_COMPARE(service.property("peers").toList().size(),2);
        reply.cmd=0xc0; reply.seq=request[0].seq; reply.parameters=request[0].parameters; other.write(Codec::pack(reply));
        QTest::qWait(40); QVERIFY(!service.property("readValid").toBool());
        board.write(Codec::pack(reply));
        QTRY_VERIFY(service.property("readValid").toBool());
        board.disconnectFromHost();
        QTRY_VERIFY(!service.property("readValid").toBool());
        service.stopListening();
        QVERIFY(!service.property("listening").toBool());
        QVERIFY(!service.property("readValid").toBool());
        QTRY_COMPARE(service.property("peers").toList().size(),0);
    }
};
QTEST_GUILESS_MAIN(IdentityTest)
#include "tst_identity.moc"


