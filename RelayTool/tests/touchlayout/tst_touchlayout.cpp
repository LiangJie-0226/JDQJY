#include <QtTest>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QQuickItem>
#include <QQuickStyle>
#include <QFontDatabase>
#include <QImage>
#include <QScopeGuard>
#include "DeviceController.h"
#include "ConfigPaths.h"
#include "UiTranslation.h"
#include <QFile>
#include "WaveformView.h"
static QQuickItem* visualItem(QQuickItem* item,const QString& name) {
    if(item->objectName()==name) return item;
    for(auto child:item->childItems()) if(auto found=visualItem(child,name)) return found;
    return nullptr;
}
class TouchLayout : public QObject {
    Q_OBJECT
private slots:
    void boardIdentityMenu() {
        DeviceController ctrl; QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("ctrl",&ctrl);
        QSignalSpy warnings(&engine,&QQmlEngine::warnings);
        engine.load(QUrl("qrc:/qml/Main.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto root=engine.rootObjects().first();
        auto button=visualItem(qobject_cast<QQuickWindow*>(root)->contentItem(),"navigationTab4"); QVERIFY(button);
        auto window=qobject_cast<QQuickWindow*>(root); QVERIFY(window);
        QTest::qWait(100);
        auto nav=root->findChild<QObject*>("navigationBar"); QVERIFY(nav);
        QVERIFY(QMetaObject::invokeMethod(nav,"revealPage",Q_ARG(QVariant,QVariant(4))));
        QTest::qWait(100);
        QVERIFY(button->isVisible());
        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,button->mapToScene(QPointF(button->width()/2,button->height()/2)).toPoint());
        auto dialog=root->findChild<QObject*>("boardIdentityPage"); QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool());
        QCOMPARE(warnings.size(),0);
    }
    void horizontalNavigation_data() { themedPages_data(); }
    void horizontalNavigation() {
        QFETCH(bool,dark);QFETCH(bool,touch);DeviceController ctrl;const auto density=ctrl.uiDensity();const bool oldDark=ctrl.themeDark();const auto restore=qScopeGuard([&]{ctrl.setUiDensity(density);ctrl.setThemeDark(oldDark);});ctrl.setUiDensity(touch?"touch":"desktop");ctrl.setThemeDark(dark);
        QQmlApplicationEngine engine;engine.rootContext()->setContextProperty("ctrl",&ctrl);QSignalSpy warnings(&engine,&QQmlEngine::warnings);engine.load(QUrl("qrc:/qml/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
        auto window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);window->resize(800,480);QTest::qWait(100);
        auto nav=window->findChild<QObject*>("navigationBar");auto scroll=window->findChild<QQuickItem*>("navigationMenuScroll");auto stack=window->findChild<QObject*>("pageStack");QVERIFY(nav&&scroll&&stack);QVERIFY(!window->findChild<QObject*>("pageSelector"));
        QVERIFY(QMetaObject::invokeMethod(nav,"selectPage",Q_ARG(QVariant,QVariant(3))));QTRY_COMPARE(stack->property("currentIndex").toInt(),3);
        auto tab=visualItem(window->contentItem(),"navigationTab3");QVERIFY(tab);QTRY_VERIFY(tab->mapToItem(scroll,QPointF(tab->width(),0)).x()<=scroll->width()+1);
        QCOMPARE(warnings.count(),0);window->grabWindow().save(QString("navigation-%1-%2.png").arg(dark?"dark":"light").arg(touch?"touch":"desktop"));
    }
    void analysisChannelSelectionIsContextual() {
        DeviceController ctrl;QQmlApplicationEngine engine;engine.rootContext()->setContextProperty("ctrl",&ctrl);engine.load(QUrl("qrc:/qml/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
        auto root=engine.rootObjects().first();auto page=root->findChild<QObject*>("analogPage");auto wave=root->findChild<WaveformView*>("waveform");QVERIFY(page&&wave);QVERIFY(!root->findChild<QObject*>("analysisChannelSelector"));
        auto toggle=[&](int ch,bool enabled){QVariant accepted;QVERIFY(QMetaObject::invokeMethod(page,"toggleChannel",Q_RETURN_ARG(QVariant,accepted),Q_ARG(QVariant,QVariant(ch)),Q_ARG(QVariant,QVariant(enabled))));QVERIFY(accepted.toBool());};
        toggle(16,true);QVERIFY(QMetaObject::invokeMethod(page,"setAnalysisChannel",Q_ARG(QVariant,QVariant(16))));QCOMPARE(wave->mainChannel(),16);
        QVERIFY(root->findChild<QObject*>("triggerAnalysisChannel")->property("text").toString().contains("AI16"));
        toggle(16,false);QCOMPARE(wave->mainChannel(),0);
        QVERIFY(QMetaObject::invokeMethod(page,"setAnalysisChannel",Q_ARG(QVariant,QVariant(16))));QCOMPARE(wave->mainChannel(),0);
    }
    void analysisConfigurationAndLockStatus() {
        DeviceController ctrl;const auto stop=qScopeGuard([&]{ctrl.shutdown();});
        QQmlApplicationEngine engine;engine.rootContext()->setContextProperty("ctrl",&ctrl);engine.load(QUrl("qrc:/qml/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
        auto window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);window->resize(800,480);
        auto page=window->findChild<QObject*>("analogPage");QVERIFY(page);QVERIFY(!page->property("vRefIndex").isValid());QVERIFY(!page->property("iRefIndex").isValid());
        QVERIFY(QMetaObject::invokeMethod(page,"openSettings"));auto drawer=window->findChild<QObject*>("settingsDrawer");QVERIFY(drawer);QTRY_VERIFY(drawer->property("opened").toBool());
        auto badge=window->findChild<QQuickItem*>("samplingLockBadge");auto analysis=window->findChild<QQuickItem*>("analysisChannelSelector");auto alias=window->findChild<QQuickItem*>("aliasField");QVERIFY(badge&&alias);QVERIFY(!analysis);QVERIFY(!badge->isVisible());
        ctrl.startSampling("demo",10240,3,0,256,50,false,true);QTRY_VERIFY(badge->isVisible());QVERIFY(!alias->isEnabled());
        auto bar=window->findChild<QObject*>("runStatusBar");QVERIFY(bar);QCOMPARE(bar->property("recordText").toString(),QString::fromUtf8("未记录"));
        ctrl.stopSampling();QTRY_COMPARE(ctrl.state(),QString("idle"));QTRY_VERIFY(!badge->isVisible());QVERIFY(alias->isEnabled());
    }
    void simulatedDigitalInputProducesVisibleHistory() {
        DeviceController ctrl;const auto shutdown=qScopeGuard([&]{ctrl.shutdown();});
        QQmlApplicationEngine engine;engine.rootContext()->setContextProperty("ctrl",&ctrl);engine.load(QUrl("qrc:/qml/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
        auto page=engine.rootObjects().first()->findChild<QObject*>("diPage");auto list=engine.rootObjects().first()->findChild<QObject*>("diEdgeList");QVERIFY(page&&list);
        ctrl.startSampling("demo",10240,3,3,256,50,false,true);
        QTRY_VERIFY_WITH_TIMEOUT(page->property("edgeCount").toInt()>32,5000);
        QCOMPARE(list->property("count").toInt(),page->property("edgeCount").toInt());
        QTRY_COMPARE_WITH_TIMEOUT(ctrl.state(),QString("idle"),5000);
    }
    void digitalTransitionsRemainRecordedAcrossPages() {
        DeviceController ctrl;QQmlApplicationEngine engine;engine.rootContext()->setContextProperty("ctrl",&ctrl);engine.load(QUrl("qrc:/qml/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
        auto root=engine.rootObjects().first();auto page=root->findChild<QObject*>("diPage");auto list=root->findChild<QObject*>("diEdgeList");QVERIFY(page&&list);
        auto sample=[&](int mask){QVERIFY(QMetaObject::invokeMethod(&ctrl,"applyDi",Q_ARG(int,mask)));};
        sample(1);QCOMPARE(page->property("edgeCount").toInt(),1);QCOMPARE(list->property("count").toInt(),1);
        sample(1);QCOMPARE(list->property("count").toInt(),1);
        sample(0);QCOMPARE(page->property("edgeCount").toInt(),2);
        root->findChild<QObject*>("pageStack")->setProperty("currentIndex",1);sample(3);QCOMPARE(list->property("count").toInt(),4);
        for(int i=0;i<300;++i)sample(i%2?3:0);
        QCOMPARE(page->property("edgeCount").toInt(),604);QCOMPARE(list->property("count").toInt(),500);
        QVERIFY(QMetaObject::invokeMethod(page,"clearHistory"));QCOMPARE(list->property("count").toInt(),0);QCOMPARE(page->property("edgeCount").toInt(),0);
        sample(3);QCOMPARE(list->property("count").toInt(),0);sample(0);QCOMPARE(list->property("count").toInt(),2);
    }
    void twoPointLayout_data() { themedPages_data(); }
    void twoPointLayout() {
        QFETCH(bool,dark);QFETCH(bool,touch);
        DeviceController ctrl;const auto oldDensity=ctrl.uiDensity();const bool oldDark=ctrl.themeDark();
        const auto restore=qScopeGuard([&]{ctrl.setThemeDark(oldDark);ctrl.setUiDensity(oldDensity);});
        ctrl.setThemeDark(dark);ctrl.setUiDensity(touch?"touch":"desktop");
        QQmlApplicationEngine engine;engine.rootContext()->setContextProperty("ctrl",&ctrl);engine.load(QUrl("qrc:/qml/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
        auto window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);window->resize(800,480);window->findChild<QObject*>("pageStack")->setProperty("currentIndex",2);
        auto popup=window->findChild<QObject*>("twoPointCalibrationPopup");QVERIFY(popup);QVERIFY(QMetaObject::invokeMethod(popup,"open"));QTRY_VERIFY(popup->property("opened").toBool());
        QVERIFY(popup->property("height").toDouble()<400);QVERIFY(popup->property("width").toDouble()<=window->width());
        auto low=window->findChild<QObject*>("calRawLow");auto high=window->findChild<QObject*>("calRawHigh");auto standardLow=window->findChild<QObject*>("calStandardLow");auto standardHigh=window->findChild<QObject*>("calStandardHigh");auto apply=window->findChild<QObject*>("applyTwoPointCalibration");QVERIFY(low&&high&&standardLow&&standardHigh&&apply);
        QVERIFY(!apply->property("enabled").toBool());low->setProperty("text","1");high->setProperty("text","2");standardLow->setProperty("text","2");standardHigh->setProperty("text","4");QVERIFY(apply->property("enabled").toBool());high->setProperty("text","1");QVERIFY(!apply->property("enabled").toBool());
        window->grabWindow().save(QString("two-point-%1-%2.png").arg(dark?"dark":"light").arg(touch?"touch":"desktop"));
    }
    void groupedChannelsAndSafeReset() {
        DeviceController ctrl;QQmlApplicationEngine engine;engine.rootContext()->setContextProperty("ctrl",&ctrl);engine.load(QUrl("qrc:/qml/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
        auto window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);window->resize(800,480);
        auto popup=window->findChild<QObject*>("channelPopup");auto grid=window->findChild<QObject*>("channelSelectionGrid");auto page=window->findChild<QObject*>("analogPage");QVERIFY(popup&&grid&&page);
        QVERIFY(QMetaObject::invokeMethod(popup,"open"));QTRY_VERIFY(popup->property("opened").toBool());
        QCOMPARE(grid->property("count").toInt(),32);popup->setProperty("group",2);QTRY_COMPARE(grid->property("count").toInt(),16);
        QVERIFY(QMetaObject::invokeMethod(page,"selectAllChannels",Q_ARG(QVariant,QVariant(false))));
        for(int ch=16;ch<24;++ch){QVariant accepted;QVERIFY(QMetaObject::invokeMethod(page,"toggleChannel",Q_RETURN_ARG(QVariant,accepted),Q_ARG(QVariant,QVariant(ch)),Q_ARG(QVariant,QVariant(true))));QVERIFY(accepted.toBool());}
        QCOMPARE(page->property("selectedCount").toInt(),8);QVariant refused;QVERIFY(QMetaObject::invokeMethod(page,"toggleChannel",Q_RETURN_ARG(QVariant,refused),Q_ARG(QVariant,QVariant(24)),Q_ARG(QVariant,QVariant(true))));QVERIFY(!refused.toBool());
        QTest::qWait(200);window->grabWindow().save("channel-selection-current.png");QVERIFY(QMetaObject::invokeMethod(popup,"close"));QTRY_VERIFY(!popup->property("visible").toBool());
        auto stack=window->findChild<QObject*>("pageStack");stack->setProperty("currentIndex",2);
        auto reset=window->findChild<QObject*>("resetDialog");QVERIFY(reset);QVERIFY(QMetaObject::invokeMethod(reset,"open"));QTRY_VERIFY(reset->property("opened").toBool());
        QVERIFY(window->activeFocusItem());QCOMPARE(window->activeFocusItem()->property("text").toString(),QString::fromUtf8("取消"));
        window->grabWindow().save("calibration-reset-current.png");QTest::keyClick(window,Qt::Key_Escape);QTRY_VERIFY(!reset->property("visible").toBool());
        stack->setProperty("currentIndex",3);auto alarm=window->findChild<QObject*>("alarmPage");QVERIFY(alarm);QVERIFY(alarm->property("monitoringText").toString().contains(QString::fromUtf8("尚未监测")));
        alarm->setProperty("curCh",16);QVERIFY(QMetaObject::invokeMethod(alarm,"loadConfig"));QCOMPARE(alarm->property("limitUnit").toString(),QString("mA"));
        auto wave=window->findChild<WaveformView*>("waveform");auto low=window->findChild<QObject*>("alarmLow");QVERIFY(wave&&low);QCOMPARE(low->property("text").toDouble(),wave->alarmConfig(16)[1].toDouble()*1000);
    }
    void languageSwitchesBothWays() {
        DeviceController ctrl; const auto oldLanguage=ctrl.language();
        QTranslator translator; QQmlApplicationEngine engine;
        const auto restore=qScopeGuard([&]{QCoreApplication::removeTranslator(&translator);ctrl.setLanguage(oldLanguage);});
        ctrl.setLanguage("zh"); engine.rootContext()->setContextProperty("ctrl",&ctrl);
        engine.load(QUrl("qrc:/qml/Main.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto root=engine.rootObjects().first();auto button=root->findChild<QObject*>("acquisitionButton");QVERIFY(button);
        QCOMPARE(button->property("text").toString(),QString::fromUtf8("开始采集"));
        for(int i=0;i<2;++i) {
            ctrl.setLanguage("en");QVERIFY(applyUiLanguage("en",translator,engine));
            QTRY_COMPARE(button->property("text").toString(),QString("Start acquisition"));
            QCOMPARE(WaveformView::channelName(25),QString("Current 10(AI25)"));
            auto group=root->findChild<QObject*>("calibrationGroup");QVERIFY(group); QCOMPARE(group->property("displayText").toString(),QString("All channels"));
            ctrl.setLanguage("zh");QVERIFY(applyUiLanguage("zh",translator,engine));
            QTRY_COMPARE(button->property("text").toString(),QString::fromUtf8("开始采集"));
        }
    }
    void spinStyle_data() { themedPages_data(); }
    void spinStyle() {
        QFETCH(bool,dark); QFETCH(bool,touch);
        DeviceController ctrl; const bool oldDark=ctrl.themeDark(); const auto oldDensity=ctrl.uiDensity();
        const auto restore=qScopeGuard([&]{ctrl.setThemeDark(oldDark);ctrl.setUiDensity(oldDensity);});
        ctrl.setThemeDark(dark);ctrl.setUiDensity(touch?"touch":"desktop");
        QQmlApplicationEngine engine;engine.rootContext()->setContextProperty("ctrl",&ctrl);engine.load(QUrl("qrc:/qml/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());auto window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);window->resize(800,600);
        auto page=window->findChild<QObject*>("analogPage");QVERIFY(page);QVERIFY(QMetaObject::invokeMethod(page,"openSettings"));QTest::qWait(350);
        auto spin=window->findChild<QQuickItem*>("blockSpin");QVERIFY(spin && spin->isVisible());
        auto plus=spin->findChild<QQuickItem*>("spinIncrease");auto minus=spin->findChild<QQuickItem*>("spinDecrease");auto editor=spin->findChild<QQuickItem*>("spinEditor");QVERIFY(plus&&minus&&editor);
        QCOMPARE(spin->height(),touch?56.0:32.0);QVERIFY(editor->x()>=minus->width());QVERIFY(editor->x()+editor->width()<=plus->x());
        auto click=[&](QQuickItem* item){QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,item->mapToScene(QPointF(item->width()/2,item->height()/2)).toPoint());};
        spin->setProperty("value",100);click(plus);QCOMPARE(spin->property("value").toInt(),101);click(minus);QCOMPARE(spin->property("value").toInt(),100);
        editor->forceActiveFocus();QTest::keyClick(window,Qt::Key_A,Qt::ControlModifier);for(auto key : {Qt::Key_1,Qt::Key_2,Qt::Key_3,Qt::Key_4}) QTest::keyClick(window,key);QTest::keyClick(window,Qt::Key_Return);QCOMPARE(spin->property("value").toInt(),1234);
        spin->setEnabled(false);click(plus);QCOMPARE(spin->property("value").toInt(),1234);spin->setEnabled(true);
        window->grabWindow().save(QString("spin-style-%1-%2.png").arg(dark?"dark":"light").arg(touch?"touch":"desktop"));
    }
    void themedPages_data() {
        QTest::addColumn<bool>("dark"); QTest::addColumn<bool>("touch");
        for(bool dark : {false,true}) for(bool touch : {false,true})
            QTest::newRow(qPrintable(QString("%1-%2").arg(dark?"dark":"light").arg(touch?"touch":"desktop"))) << dark << touch;
    }
    void themedPages() {
        QFETCH(bool,dark); QFETCH(bool,touch);
        DeviceController ctrl;
        const bool previousDark=ctrl.themeDark(); const QString previousDensity=ctrl.uiDensity();
        const auto restore=qScopeGuard([&]{ ctrl.setThemeDark(previousDark); ctrl.setUiDensity(previousDensity); });
        ctrl.setThemeDark(dark); ctrl.setUiDensity(touch?"touch":"desktop");
        QQmlApplicationEngine engine; engine.rootContext()->setContextProperty("ctrl",&ctrl);
        engine.load(QUrl("qrc:/qml/Main.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto window=qobject_cast<QQuickWindow*>(engine.rootObjects().first()); QVERIFY(window);
        window->resize(800,480);
        auto stack=window->findChild<QQuickItem*>("pageStack"); QVERIFY(stack);
        stack->setProperty("currentIndex",2); QTest::qWait(100);
        auto group=window->findChild<QObject*>("calibrationGroup"); QVERIFY(group);
        QVERIFY(group->property("width").toReal() >= (touch?160:132));
        group->setProperty("currentIndex",1); QMetaObject::invokeMethod(group,"activated",Q_ARG(int,1));
        auto voltage=visualItem(window->contentItem(),"calibrationRow0");
        auto current=visualItem(window->contentItem(),"calibrationRow16"); QVERIFY(voltage && current);
        QVERIFY(voltage->isVisible()); QVERIFY(!current->isVisible());
        auto reset=window->findChild<QObject*>("resetDialog"); QVERIFY(reset);
        QVERIFY(QMetaObject::invokeMethod(reset,"open")); QTRY_VERIFY(reset->property("opened").toBool());
        QVERIFY(reset->property("width").toReal()<=800); QMetaObject::invokeMethod(reset,"close"); QTRY_VERIFY(!reset->property("visible").toBool());
        window->grabWindow().save(QString("calibration-%1-%2.png").arg(dark?"dark":"light").arg(touch?"touch":"desktop"));
        stack->setProperty("currentIndex",3); QTest::qWait(100);
        auto alarmPage=window->findChild<QObject*>("alarmPage"); QVERIFY(alarmPage);
        alarmPage->setProperty("configExpanded",true);
        auto configDrawer=window->findChild<QObject*>("alarmConfigDrawer"); QVERIFY(configDrawer); QTRY_VERIFY(configDrawer->property("opened").toBool());
        auto apply=window->findChild<QQuickItem*>("applyAlarm"); QVERIFY(apply);
        auto low=window->findChild<QObject*>("alarmLow"); auto high=window->findChild<QObject*>("alarmHigh"); QVERIFY(low && high);
        low->setProperty("text","bad"); QVERIFY(!apply->isEnabled());
        low->setProperty("text","10"); high->setProperty("text","5"); QVERIFY(!apply->isEnabled());
        low->setProperty("text","-10"); high->setProperty("text","10");
        window->findChild<QObject*>("alarmDeadband")->setProperty("text","0");
        window->findChild<QObject*>("alarmDelay")->setProperty("text","5"); QVERIFY(apply->isEnabled());
        const QPointF location=apply->mapToScene(QPointF()); QVERIFY(location.x()>=0); QVERIFY(location.x()+apply->width()<=800);
        window->grabWindow().save(QString("alarm-config-%1-%2.png").arg(dark?"dark":"light").arg(touch?"touch":"desktop"));
        const QString path=ConfigPaths::filePath("alarm.ini"); QFile file(path); const bool exists=file.exists(); QByteArray original;
        if(exists) { QVERIFY(file.open(QIODevice::ReadOnly)); original=file.readAll(); file.close(); }
        const auto restoreAlarm=qScopeGuard([&]{ if(exists) { if(file.open(QIODevice::WriteOnly|QIODevice::Truncate)) { file.write(original); file.close(); } } else QFile::remove(path); });
        auto wave=window->findChild<WaveformView*>("waveform"); QVERIFY(wave);
        wave->clearAlarmEvents(); wave->setAlarmConfig(0,true,-10,10,0,1);
        QVector<double> block(32,0); block[0]=20; wave->appendBlock(0,100,block);
        block[0]=0; wave->appendBlock(1,100,block); block[0]=20; wave->appendBlock(2,100,block);
        auto eventList=window->findChild<QObject*>("alarmEventList"); QVERIFY(eventList);
        QTRY_COMPARE(eventList->property("count").toInt(),3);
        alarmPage->setProperty("eventFilter",1); QTRY_COMPARE(eventList->property("count").toInt(),2);
        alarmPage->setProperty("eventFilter",2); QTRY_COMPARE(eventList->property("count").toInt(),1);
        alarmPage->setProperty("eventFilter",0); alarmPage->setProperty("configExpanded",false); QTRY_VERIFY(!configDrawer->property("visible").toBool());
        auto clear=window->findChild<QObject*>("clearDialog"); QVERIFY(clear);
        QVERIFY(QMetaObject::invokeMethod(clear,"open")); QTRY_VERIFY(clear->property("opened").toBool());
        QVERIFY(clear->property("width").toReal()<=800); QMetaObject::invokeMethod(clear,"close"); QTRY_VERIFY(!clear->property("visible").toBool());
        QCOMPARE(wave->alarmEvents().size(),3);
        window->grabWindow().save(QString("alarm-%1-%2.png").arg(dark?"dark":"light").arg(touch?"touch":"desktop"));
    }
    void sizes_data() {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<bool>("touchMode");
        for (const auto size : {QSize(800,480), QSize(800,600), QSize(1024,600), QSize(1024,768),
                                QSize(1280,720), QSize(1280,800), QSize(1280,1024), QSize(1366,768),
                                QSize(1440,900), QSize(1600,900), QSize(1680,1050), QSize(1920,1080),
                                QSize(1920,1200), QSize(2560,1440), QSize(3840,2160), QSize(1080,1920)})
            for (bool touch : {false, true})
                QTest::newRow(qPrintable(QString("%1-%2x%3").arg(touch ? "touch" : "desktop").arg(size.width()).arg(size.height()))) << size << touch;
    }
    void sizes() {
        QFETCH(QSize, size);
        QFETCH(bool, touchMode);
        DeviceController ctrl;
        const QString previousDensity = ctrl.uiDensity();
        const auto restoreDensity = qScopeGuard([&] { ctrl.setUiDensity(previousDensity); });
        ctrl.setUiDensity(touchMode ? "touch" : "desktop");
        QCOMPARE(ctrl.touchUi(), touchMode);
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("ctrl", &ctrl);
        engine.load(QUrl("qrc:/qml/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(size);
        QTest::qWait(150);
        auto *wave = window->findChild<QQuickItem*>("waveform");
        auto *button = window->findChild<QQuickItem*>("acquisitionButton");
        auto *page = window->findChild<QQuickItem*>("analogPage");
        QVERIFY(wave && button && page);
        QVERIFY2(wave->width() >= 400, qPrintable(QString::number(wave->width())));
        QVERIFY2(wave->height() >= 180, qPrintable(QString::number(wave->height())));
        QVERIFY(button->height() >= (touchMode ? 56 : 32));
        if (!touchMode) QVERIFY(button->height() <= 40);
        QVERIFY(button->width() >= (touchMode ? 56 : 32));
        const QPointF pos = button->mapToScene(QPointF());
        QVERIFY(pos.x() >= 0 && pos.y() >= 0);
        QVERIFY(pos.x() + button->width() <= size.width());
        QVERIFY(pos.y() + button->height() <= size.height());
        auto *statusBar = window->findChild<QQuickItem*>("runStatusBar");
        QVERIFY(statusBar && statusBar->isVisible());
        const QPointF statusPosition=statusBar->mapToScene(QPointF());
        QVERIFY(statusPosition.y()+statusBar->height() <= size.height()+1);
        QVERIFY(wave->mapToScene(QPointF(0,wave->height())).y() <= statusPosition.y());
        auto *stack = window->findChild<QQuickItem*>("pageStack");
        QVERIFY(stack);
        for (int index=1; index<4; ++index) {
            stack->setProperty("currentIndex", index);
            QTest::qWait(20);
            auto pageImage = window->grabWindow();
            if (!pageImage.isNull() && size == QSize(1024,600)) pageImage.save(QString("page-%1.png").arg(index));
        }
        stack->setProperty("currentIndex", 0);
        QTest::qWait(20);
        const auto screenshot = window->grabWindow();
        if (!screenshot.isNull()) screenshot.save(QString("layout-%1-%2x%3.png").arg(touchMode ? "touch" : "desktop").arg(size.width()).arg(size.height()));
        auto *nav = window->findChild<QQuickItem*>("navigationBar");
        QVERIFY(nav);
        const qreal previousHeight = nav->height();
        ctrl.setUiDensity(touchMode ? "desktop" : "touch");
        QTest::qWait(30);
        QVERIFY(touchMode ? nav->height() < previousHeight : nav->height() > previousHeight);
        ctrl.setUiDensity(touchMode ? "touch" : "desktop");
        QTest::qWait(30);
        QCOMPARE(nav->height(), previousHeight);
        auto *runInfo = window->findChild<QQuickItem*>("runStatusDetailsButton");
        QVERIFY(runInfo);
        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,runInfo->mapToScene(QPointF(runInfo->width()/2,runInfo->height()/2)).toPoint());
        auto *runPopup=window->findChild<QObject*>("runStatusDetails");
        QTRY_VERIFY(runPopup && runPopup->property("opened").toBool());
        QVERIFY(runPopup->property("height").toReal()<=size.height()-32);
        QVERIFY(runPopup->property("width").toReal()<=size.width()-32);
        const auto infoImage=window->grabWindow();
        if(!infoImage.isNull()) infoImage.save(QString("status-details-%1.png").arg(touchMode?"touch":"desktop"));
        QMetaObject::invokeMethod(runPopup,"close");
        QTRY_VERIFY(!runPopup->property("visible").toBool());
        const QPointF waveOrigin = wave->mapToScene(QPointF());
        const QSizeF waveSize(wave->width(), wave->height());
        ctrl.errorOccurred(QString(1500, QLatin1Char('E')));
        QTest::qWait(20);
        QCOMPARE(wave->mapToScene(QPointF()), waveOrigin);
        QCOMPARE(QSizeF(wave->width(), wave->height()), waveSize);
        auto *status = window->findChild<QQuickItem*>("statusButton");
        QVERIFY(status);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                         status->mapToScene(QPointF(status->width()/2,status->height()/2)).toPoint());
        QTest::qWait(100);
        auto *detail = window->findChild<QObject*>("statusPopup");
        QTRY_VERIFY(detail && detail->property("opened").toBool());
        QCOMPARE(QSizeF(wave->width(), wave->height()), waveSize);
        QMetaObject::invokeMethod(detail,"close");
        QTRY_VERIFY(!detail->property("visible").toBool());
        QTest::qWait(100);
        auto *more = window->findChild<QQuickItem*>("moreButton");
        QVERIFY(more);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                         more->mapToScene(QPointF(more->width()/2,more->height()/2)).toPoint());
        QTest::qWait(100);
        auto *menu = window->findChild<QObject*>("moreMenu");
        QTRY_VERIFY(menu && menu->property("opened").toBool());
        QCOMPARE(QSizeF(wave->width(), wave->height()), waveSize);
        QMetaObject::invokeMethod(menu,"close");
        QTRY_VERIFY(!menu->property("visible").toBool());
        QTest::qWait(100);
        QVERIFY(stack->mapToScene(QPointF()).y() <= 90);
        if (!page->property("compact").toBool()) {
            auto *panel = window->findChild<QQuickItem*>("settingsPanel");
            auto *toggle = window->findChild<QQuickItem*>("panelToggle");
            QVERIFY(panel && toggle);
            const qreal expandedWidth = panel->width();
            const qreal expandedWaveWidth = wave->width();
            QVERIFY(expandedWidth >= 400);
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                             toggle->mapToScene(QPointF(toggle->width()/2,toggle->height()/2)).toPoint());
            QTRY_VERIFY(!panel->isVisible());
            QTRY_VERIFY(wave->width() > expandedWaveWidth);
            QVERIFY(toggle->isVisible());
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                             toggle->mapToScene(QPointF(toggle->width()/2,toggle->height()/2)).toPoint());
            QTRY_VERIFY(panel->isVisible() && panel->width() >= 400);
            QTest::qWait(200);
            QVERIFY(panel->width() >= 400);
        }
        if (page->property("compact").toBool()) {
            QVERIFY(QMetaObject::invokeMethod(page, "openSettings"));
            QTest::qWait(350);
            QObject *drawer = window->findChild<QObject*>("settingsDrawer");
            QVERIFY(drawer);
            QVERIFY(drawer->property("opened").toBool());
            auto *form = window->findChild<QQuickItem*>("configScroll");
            QVERIFY(form && form->isVisible());
            QVERIFY(form->height() > 180);
            QVERIFY(form->width() <= size.width());
            auto drawerImage = window->grabWindow();
            if (!drawerImage.isNull() && size == QSize(1024,600)) drawerImage.save("drawer.png");
            QObject *alias = window->findChild<QObject*>("aliasField");
            QVERIFY(alias);
            auto *aliasItem = qobject_cast<QQuickItem*>(alias);
            QVERIFY(aliasItem);
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                             aliasItem->mapToScene(QPointF(aliasItem->width()/2, aliasItem->height()/2)).toPoint());
            QTest::qWait(20);
            QVERIFY(!alias->findChild<QObject*>("touchKeyboard")->property("opened").toBool());
            auto *touch = QTest::createTouchDevice();
            const QPoint inputPosition = aliasItem->mapToScene(QPointF(aliasItem->width()/2, aliasItem->height()/2)).toPoint();
            QTest::touchEvent(window, touch).press(0, inputPosition, window);
            QTest::touchEvent(window, touch).release(0, inputPosition, window);
            QTest::qWait(100);
            QObject *keyboard = alias->findChild<QObject*>("touchKeyboard");
            QTRY_VERIFY(keyboard && keyboard->property("opened").toBool());
            auto keyboardImage = window->grabWindow();
            if (!keyboardImage.isNull() && size == QSize(1024,600)) keyboardImage.save("keyboard.png");
            keyboard->setProperty("draft", "DDADev9");
            QVERIFY(QMetaObject::invokeMethod(keyboard, "accept"));
            QCOMPARE(alias->property("text").toString(), QString("DDADev9"));
            QObject *block = window->findChild<QObject*>("blockSpin");
            QVERIFY(block);
            QVERIFY(QMetaObject::invokeMethod(block, "openKeyboard"));
            QTest::qWait(100);
            keyboard = block->findChild<QObject*>("touchKeyboard");
            QTRY_VERIFY(keyboard && keyboard->property("opened").toBool());
            keyboard->setProperty("draft", "-1");
            QVERIFY(QMetaObject::invokeMethod(keyboard, "accept"));
            QVERIFY(keyboard->property("opened").toBool());
            keyboard->setProperty("draft", "2048");
            QVERIFY(QMetaObject::invokeMethod(keyboard, "accept"));
            QCOMPARE(block->property("value").toInt(), 2048);
            QMetaObject::invokeMethod(drawer, "close");
            for (const auto name : {"channelPopup", "triggerPopup"}) {
                QObject *popup = window->findChild<QObject*>(name);
                QVERIFY(popup);
                QVERIFY(QMetaObject::invokeMethod(popup, "open"));
                QTest::qWait(50);
                QVERIFY(popup->property("width").toReal() <= size.width());
                QVERIFY(popup->property("height").toReal() <= page->height());
                QMetaObject::invokeMethod(popup, "close");
            }
        }
    }
};
int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    QFontDatabase::addApplicationFont("C:/Windows/Fonts/msyh.ttc");
    QQuickStyle::setStyle("Fusion");
    qRegisterMetaType<QVector<double>>();
    qmlRegisterType<WaveformView>("JY5323",1,0,"WaveformView");
    TouchLayout test;
    return QTest::qExec(&test,argc,argv);
}
#include "tst_touchlayout.moc"
