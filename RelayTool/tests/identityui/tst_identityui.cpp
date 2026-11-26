/** @file tst_identityui.cpp @brief 真实身份服务和QML弹窗验证。作者 Liangjie；创建日期：2026-10-29。 */
#include <QtTest>
#include <QQmlEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickWindow>
#include <QQuickStyle>
#include <QFontDatabase>
#include <QTcpServer>
#include <QTcpSocket>
#include "BoardIdentityService.h"
class IdentityUiTest : public QObject {
    Q_OBJECT
private slots:
    void dialog_data() {
        QTest::addColumn<bool>("dark"); QTest::addColumn<bool>("touch");
        QTest::newRow("light-desktop")<<false<<false;
        QTest::newRow("dark-desktop")<<true<<false;
        QTest::newRow("light-touch")<<false<<true;
        QTest::newRow("dark-touch")<<true<<true;
    }
    void dialog() {
        QFETCH(bool,dark); QFETCH(bool,touch);
        BoardIdentityService service;
        QQmlEngine engine;
        QQmlComponent controller(&engine);
        controller.setData("import QtQuick; QtObject { property bool themeDark: false; property bool touchUi: false }",QUrl());
        QScopedPointer<QObject> ctrl(controller.create()); QVERIFY(ctrl);
        ctrl->setProperty("themeDark",dark); ctrl->setProperty("touchUi",touch);
        engine.rootContext()->setContextProperty("ctrl",ctrl.data());
        engine.rootContext()->setContextProperty("identityService", &service);
        QSignalSpy warnings(&engine,&QQmlEngine::warnings);
        QQmlComponent component(&engine);
        component.setData(R"(import QtQuick
import QtQuick.Controls
import "qrc:/qml/pages"
ApplicationWindow { width:800; height:480; visible:true
    BoardIdentityPage { anchors.fill: parent; service: identityService }
})",QUrl("qrc:/identity-ui-test.qml"));
        QScopedPointer<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        auto window=qobject_cast<QQuickWindow*>(root.data()); QVERIFY(window);
        QTest::qWait(100);
        auto dialog=root->findChild<QObject*>("boardIdentityPage"); QVERIFY(dialog);
        QCOMPARE(dialog->property("width").toInt(),800);
        QVERIFY(dialog->property("height").toInt()<=480);
        auto port=root->findChild<QObject*>("identityPort"); QVERIFY(port);
        QCOMPARE(port->property("value").toInt(),6000);
        QVERIFY(!service.listening());
        QTcpServer reserve; QVERIFY(reserve.listen(QHostAddress::LocalHost,0));
        const int freePort=reserve.serverPort(); reserve.close();
        QVERIFY(port->setProperty("value",freePort));
        auto start=root->findChild<QObject*>("identityStartListening"); QVERIFY(start);
        QVERIFY(QMetaObject::invokeMethod(start,"clicked"));
        QVERIFY(service.listening());
        QTcpSocket board; board.connectToHost(QHostAddress::LocalHost,freePort);
        QTRY_COMPARE(service.peers().size(),1);
        service.setSelectedPeer(service.peers().first().toMap().value("id").toInt());
        service.readIdentity();
        QTRY_VERIFY(board.bytesAvailable()>0);
        BacpBoardIdentityCodec codec;
        auto frames=codec.feed(board.readAll()); QCOMPARE(frames.size(),1);
        auto frame=frames.first(); frame.cmd=0xc0; frame.flags=2;
        frame.payload=BacpBoardIdentityCodec::encodeIdentity({{"sn","OLD-SN"},{"boardType","GD32"},{"revision",7}});
        board.write(BacpBoardIdentityCodec::pack(frame));
        QTRY_VERIFY(service.readValid());
        auto sn=root->findChild<QObject*>("identitySn"); QVERIFY(sn);
        QTRY_COMPARE(sn->property("text").toString(),QString("OLD-SN"));
        sn->setProperty("text","NEW-SN");
        auto write=root->findChild<QObject*>("identityWrite"); QVERIFY(write);
        QVERIFY(QMetaObject::invokeMethod(write,"clicked"));
        auto confirmation=root->findChild<QObject*>("identityOverwriteConfirmation"); QVERIFY(confirmation);
        QTRY_VERIFY(confirmation->property("visible").toBool());
        QVERIFY(!service.busy()); // 覆盖确认前不得发送写入。
        QVERIFY(QMetaObject::invokeMethod(root->findChild<QObject*>("identityCancelWrite"),"clicked"));
        QVERIFY(!service.busy());
        QVERIFY(QMetaObject::invokeMethod(write,"clicked"));
        QTRY_VERIFY(confirmation->property("visible").toBool());
        service.stopListening();
        QTRY_VERIFY(!confirmation->property("visible").toBool());
        QTRY_COMPARE(sn->property("text").toString(),QString());
        QVERIFY(!service.readValid());
        window->grabWindow().save(QString("identity-page-%1-%2.png").arg(dark?"dark":"light").arg(touch?"touch":"desktop"));
        QCOMPARE(warnings.size(),0);
    }
};
int main(int argc,char **argv) {
    QGuiApplication app(argc,argv); QQuickStyle::setStyle("Fusion");
    QFontDatabase::addApplicationFont("C:/Windows/Fonts/msyh.ttc");
    IdentityUiTest test; return QTest::qExec(&test,argc,argv);
}
#include "tst_identityui.moc"
