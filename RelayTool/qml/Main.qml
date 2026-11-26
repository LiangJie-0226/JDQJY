import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "components"
import "pages"

/** 应用骨架：窗口 + 顶部导航（PageNavBar）+ 三页容器（StackLayout，切页不停采集）。
 *  页面实现：pages/AnalogPage.qml（模拟量）、pages/DiPage.qml（开关量）、
 *  pages/CalibrationPage.qml（通道校准，需传入 wave 引用）。 */
ApplicationWindow {
    id: root
    objectName: "mainWindow"
    width: Math.min(1440, Screen.desktopAvailableWidth)
    height: Math.min(900, Screen.desktopAvailableHeight)
    minimumWidth: 800
    minimumHeight: 480
    font.pixelSize: theme.fontBody
    readonly property bool compact: width < 1280
    readonly property bool shortScreen: height < 700
    visible: true
    title: ctrl.appTitle
    Theme { id: theme }
    color: theme.windowBg
    palette.windowText: theme.textMain
    palette.window: theme.cardBg
    palette.base: theme.inputBg
    palette.alternateBase: theme.cardAlt
    palette.text: theme.textMain
    palette.button: theme.cardAlt
    palette.buttonText: theme.textMain
    palette.highlight: theme.primary
    palette.highlightedText: "#ffffff"
    palette.placeholderText: theme.textWeak
    palette.mid: theme.border
    palette.dark: theme.border
    palette.light: theme.cardBg
    palette.disabled.text: theme.textWeak
    palette.disabled.buttonText: theme.textWeak
    palette.disabled.windowText: theme.textWeak


    function toggleAcquisition() {
        if (ctrl.state === "idle") analogPage.startAcquisition()
        else if (ctrl.state === "replaying") ctrl.stopReplay()
        else if (ctrl.state === "collecting") ctrl.stopSampling()
    }
    Shortcut { sequence: "F11"; onActivated: root.visibility === Window.FullScreen ? root.showNormal() : root.showFullScreen() }
    Shortcut { sequence: "Ctrl+Space"; onActivated: root.toggleAcquisition() }

    onClosing: function (close) {
        close.accepted = ctrl.shutdown()
    }

    // ===== 全局快捷键（示波器习惯） =====
    Shortcut { sequence: "Ctrl+1"; onActivated: { navBar.currentIndex = 0; pageStack.currentIndex = 0 } }
    Shortcut { sequence: "Ctrl+2"; onActivated: { navBar.currentIndex = 1; pageStack.currentIndex = 1 } }
    Shortcut { sequence: "Ctrl+3"; onActivated: { navBar.currentIndex = 2; pageStack.currentIndex = 2 } }
    Shortcut { sequence: "Ctrl+4"; onActivated: { navBar.currentIndex = 3; pageStack.currentIndex = 3 } }
    Shortcut { sequence: "Ctrl+F"; onActivated: analogPage.wave.frozen = !analogPage.wave.frozen }
    Shortcut { sequence: "Ctrl+D"; enabled: !analogPage.wave.spectrumMode && !analogPage.wave.trendMode; onActivated: analogPage.wave.cursorsVisible = !analogPage.wave.cursorsVisible }
    Shortcut { sequence: "Ctrl+T"; onActivated: analogPage.wave.trendMode = !analogPage.wave.trendMode }

    Connections {
        target: analogPage
        function onErrorBannerChanged() {
            if (analogPage.errorBanner.length && analogPage.noticeKind !== "error") {
                toast.message = analogPage.errorBanner
                toast.open()
                toastTimer.restart()
            } else toast.close()
        }
    }
    Popup {
        enter: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 160; easing.type: Easing.OutCubic }
            NumberAnimation { property: "scale"; from: 0.98; to: 1; duration: 160; easing.type: Easing.OutCubic }
        }
        exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 100 } }
        id: toast
        objectName: "statusToast"
        property string message: ""
        parent: Overlay.overlay
        x: Math.max(8, parent.width - width - 16)
        y: theme.navigationHeight + 16
        width: Math.min(420, parent.width - 32)
        padding: 14
        modal: false
        focus: false
        closePolicy: Popup.CloseOnPressOutside | Popup.CloseOnEscape
        contentItem: Label { text: toast.message; wrapMode: Text.WrapAnywhere; maximumLineCount: 3; elide: Text.ElideRight }
        Timer { id: toastTimer; interval: 3500; onTriggered: toast.close() }
    }

    footer: RunStatusBar { }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: root.shortScreen ? 6 : 10
        spacing: root.shortScreen ? 6 : 10

        PageNavBar {
            id: navBar
            Layout.fillWidth: true
            noticeText: analogPage.errorBanner
            noticeKind: analogPage.noticeKind
            fullscreen: root.visibility === Window.FullScreen
            displayFrozen: analogPage.wave.frozen
            onPageSelected: function(index) { pageStack.currentIndex = index }
            onAcquisitionRequested: root.toggleAcquisition()
            onSettingsRequested: { navBar.currentIndex = 0; pageStack.currentIndex = 0; analogPage.openSettings() }
            onBoardIdentityRequested: navBar.selectPage(4)
            onFullscreenRequested: root.visibility === Window.FullScreen ? root.showNormal() : root.showFullScreen()
        }

        StackLayout {
            id: pageStack
            objectName: "pageStack"
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: 0
            property Item transitionPage: null
            onCurrentIndexChanged: {
                pageFade.stop()
                for (let i = 0; i < children.length; ++i) children[i].opacity = 1
                transitionPage = children[currentIndex] || null
                if (transitionPage) pageFade.restart()
            }
            NumberAnimation {
                id: pageFade
                target: pageStack.transitionPage
                property: "opacity"
                from: 0.75; to: 1
                duration: theme.motionNormal
                easing.type: Easing.OutCubic
            }

            AnalogPage {
                id: analogPage
            }

            DiPage {
            }

            CalibrationPage {
                view: analogPage.wave
            }

            AlarmPage {
                view: analogPage.wave
            }

            BoardIdentityPage { service: typeof boardIdentityService !== "undefined" ? boardIdentityService : null }
        }
    }
}

