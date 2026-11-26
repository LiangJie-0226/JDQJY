#include <QGuiApplication>
#include <QQuickStyle>
#include <QMetaType>
#include <QTranslator>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QVector>
#include "DeviceController.h"
#include "identity/BoardIdentityService.h"
#include "SafeApplication.h"
#include "RuntimeDiagnostics.h"
#include "UiTranslation.h"
#include <QTimer>
#include <QDebug>
#include "WaveformView.h"

/** @brief 桌面版入口：加载QML主界面，把设备控制器作为上下文属性注入，
 * 并把采集块信号在C++侧直连波形控件（整块 QVector 一次跨界，避免逐值经过QML）。 */
int main(int argc, char* argv[]) {
    SafeApplication app(argc, argv);
    RuntimeDiagnostics::install();
    QQuickStyle::setStyle(QStringLiteral("Fusion")); // 使用支持调色板的控件，避免Windows原生白底与深色文字冲突
    QGuiApplication::setOrganizationName(QStringLiteral("Dsas"));
    QGuiApplication::setApplicationName(QStringLiteral("RelayTool"));
    qRegisterMetaType<QVector<double>>(); // blockReady经排队连接跨线程，需注册元类型

    qmlRegisterType<WaveformView>("JY5323", 1, 0, "WaveformView");

    app.setWindowIcon(QIcon(QStringLiteral(":/qml/icons/app.png")));
    DeviceController controller;
    BoardIdentityService boardIdentityService;
    QObject::connect(&controller,&DeviceController::errorOccurred,&app,[](const QString& message) { qWarning().noquote()<<message; });
    app.onUnexpectedError=[&controller](const QString& message) {
        QTimer::singleShot(0,&controller,[&controller,message] { controller.handleUnexpectedError(message); });
    };
    app.setApplicationDisplayName(controller.appTitle());
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("ctrl"), &controller);
    engine.rootContext()->setContextProperty(QStringLiteral("boardIdentityService"), &boardIdentityService);

    // Compile-time embedded translations are available without external deployment.
    QTranslator enTranslator;
    const auto applyLanguage = [&engine, &enTranslator](const QString& lang) {
        applyUiLanguage(lang, enTranslator, engine);
    };
    applyLanguage(controller.language());
    QObject::connect(&controller, &DeviceController::languageChanged, &app,
                     [&applyLanguage](const QString& lang) { applyLanguage(lang); });

    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    if (engine.rootObjects().isEmpty()) {
        qCritical("Main QML could not be loaded; showing diagnostic window");
        engine.loadData(R"(import QtQuick
import QtQuick.Controls
ApplicationWindow {
    visible: true; width: 640; height: 320; title: "JY5323 - startup error"
    Label { anchors.centerIn: parent; width: parent.width-48; wrapMode: Text.WordWrap; text: "界面加载失败。请查看 data/logs/runtime.log，检查程序文件是否完整。" }
})");
        if(engine.rootObjects().isEmpty()) return 1;
    }

    if (auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().constFirst())) {
        if (auto* wave = window->findChild<WaveformView*>()) {
            // 循环线程发块→排队到GUI线程绘制；auto连接按接收者线程亲和自动排队。
            QObject::connect(&controller, &DeviceController::blockReady,
                             wave, &WaveformView::appendBlock);
        }
    }
    const int result=QGuiApplication::exec();
    app.onUnexpectedError={};
    controller.shutdown();
    qInfo("Application closed");
    return result;
}
