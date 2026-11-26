import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."

Rectangle {
    id: nav
    objectName: "navigationBar"
    color: theme.cardBg
    implicitHeight: theme.navigationHeight
    border.color: theme.borderLight
    readonly property bool compact: width < 1100
    property Theme theme: Theme { }
    property int currentIndex: 0
    property string noticeText: ""
    property string noticeKind: "info"
    property bool fullscreen: false
    property bool displayFrozen: false
    readonly property bool hasError: noticeText.length > 0 && noticeKind === "error"
    readonly property string runText: ctrl.state === "collecting" ? qsTr("采集中") : ctrl.state === "replaying" ? qsTr("回放中") : ctrl.state === "stopping" ? qsTr("停止中") : qsTr("待机")
    readonly property var pageTitles: [qsTr("模拟量采集"), qsTr("开关量采集"), qsTr("通道校准"), qsTr("报警事件"), qsTr("板卡身份")]
    readonly property var pageIcons: ["wave", "digital", "calibrate", "bell", "settings"]
    signal pageSelected(int index)
    signal acquisitionRequested()
    signal settingsRequested()
    signal boardIdentityRequested()
    signal fullscreenRequested()
    function revealPage(index) {
        const tab=menuTabs.itemAt(index)
        if(!tab)return
        if(tab.x < menuScroll.contentX)menuScroll.contentX=tab.x
        else if(tab.x+tab.width > menuScroll.contentX+menuScroll.width)menuScroll.contentX=tab.x+tab.width-menuScroll.width
        menuScroll.contentX=Math.max(0,Math.min(menuScroll.contentX,Math.max(0,menuScroll.contentWidth-menuScroll.width)))
    }
    onCurrentIndexChanged: Qt.callLater(function(){nav.revealPage(nav.currentIndex)})
    function selectPage(index) { currentIndex = index; pageSelected(index) }
    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 8
        anchors.rightMargin: 8
        spacing: 8
        RowLayout {
            objectName: "applicationBrand"
            Layout.preferredWidth: nav.compact ? (theme.touch ? 190 : 170) : nav.width >= 1400 ? 250 : 190
            Layout.maximumWidth: Layout.preferredWidth
            Layout.rightMargin: nav.compact ? 4 : 12
            spacing: 10
            Rectangle {
                Layout.preferredWidth: theme.touch ? 36 : 28
                Layout.preferredHeight: width
                radius: 7
                color: Qt.rgba(theme.primary.r, theme.primary.g, theme.primary.b, theme.dark ? 0.16 : 0.08)
                Image {
                    objectName: "applicationBrandIcon"
                    anchors.fill: parent
                    anchors.margins: 3
                    source: "qrc:/qml/icons/app.png"
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                    mipmap: true
                }
            }
            Label {
                objectName: "applicationBrandTitle"
                Layout.fillWidth: true
                text: ctrl.appTitle
                elide: Text.ElideRight
                maximumLineCount: 1
                font.weight: Font.DemiBold
                font.pixelSize: theme.touch ? 18 : 16
                color: theme.textMain
                Accessible.name: ctrl.appTitle
                HoverHandler { id: brandHover }
                ToolTip.visible: brandHover.hovered && truncated
                ToolTip.text: ctrl.appTitle
            }
        }
        Flickable {
            id: menuScroll
            objectName: "navigationMenuScroll"
            Layout.fillWidth: true
            Layout.minimumWidth: theme.touch ? 150 : 120
            Layout.preferredHeight: theme.controlHeight
            contentWidth: menuRow.implicitWidth
            contentHeight: height
            flickableDirection: Flickable.HorizontalFlick
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            onWidthChanged: Qt.callLater(function(){nav.revealPage(nav.currentIndex)})
            ScrollIndicator.horizontal: ScrollIndicator { }
            Row {
                id: menuRow
                spacing: theme.touch ? 10 : 6
                Repeater {
                    id: menuTabs
                    model: nav.pageTitles
                    delegate: TouchButton {
                        id: tabButton
                        required property int index
                        required property string modelData
                        objectName: "navigationTab" + index
                        text: modelData
                        height: theme.controlHeight
                        leftPadding: theme.touch ? 14 : 10
                        rightPadding: leftPadding
                        flat: true
                        checkable: true
                        checked: nav.currentIndex === index
                        font.weight: checked ? Font.DemiBold : Font.Normal
                        icon.source: "qrc:/qml/icons/" + nav.pageIcons[index] + ".svg"
                        icon.width: theme.iconSize
                        icon.height: theme.iconSize
                        icon.color: checked ? theme.primary : theme.textSub
                        palette.buttonText: checked ? theme.primary : theme.textSub
                        background: Rectangle {
                            radius: theme.radius
                            color: tabButton.checked ? Qt.rgba(theme.primary.r,theme.primary.g,theme.primary.b,theme.dark ? 0.18 : 0.08) : tabButton.hovered || tabButton.down ? theme.cardAlt : "transparent"
                            border.color: tabButton.checked || tabButton.activeFocus ? Qt.rgba(theme.primary.r,theme.primary.g,theme.primary.b,0.4) : "transparent"
                            Behavior on color { ColorAnimation { duration: theme.motionFast } }
                        }
                        onClicked: nav.selectPage(index)
                        onActiveFocusChanged: if(activeFocus)nav.revealPage(index)
                        ToolTip.visible: hovered && width < implicitWidth
                        ToolTip.text: text
                    }
                }
            }
        }
        IconButton {
            id: statusButton
            objectName: "statusButton"
            symbol: nav.hasError ? "alert" : "info"
            text: (nav.hasError ? qsTr("异常 · 查看详情") : nav.runText + (nav.displayFrozen ? qsTr(" · 画面冻结，后台继续采集") : "") + qsTr(" · 查看详情"))
            icon.color: nav.hasError ? theme.error : ctrl.state === "collecting" ? theme.running : theme.textSub
            onClicked: statusPopup.open()
        }
        Label {
            visible: !nav.compact
            text: nav.hasError ? qsTr("异常") : nav.runText + (nav.displayFrozen ? qsTr(" · 画面冻结") : "")
            color: nav.hasError ? theme.error : theme.textSub
        }
        IconButton {
            objectName: "acquisitionButton"
            display: AbstractButton.TextBesideIcon
            implicitWidth: Math.max(theme.touch ? 140 : 110, implicitContentWidth + leftPadding + rightPadding)
            palette.highlight: ctrl.state === "collecting" || ctrl.state === "replaying" ? theme.error : theme.primary
            symbol: ctrl.state === "idle" ? "play" : "stop"
            text: ctrl.state === "idle" ? qsTr("开始采集") : ctrl.state === "replaying" ? qsTr("停止回放") : ctrl.state === "stopping" ? qsTr("正在停止…") : qsTr("停止采集")
            highlighted: true
            enabled: ctrl.state !== "stopping"
            onClicked: nav.acquisitionRequested()
        }
        IconButton {
            objectName: "moreButton"
            symbol: "more"
            text: qsTr("更多操作")
            onClicked: moreMenu.open()
            Menu {
                id: moreMenu
                objectName: "moreMenu"
                x: parent.width - width
                y: parent.height
                width: 240
                height: Math.min(implicitHeight, nav.Window.window ? nav.Window.window.height - nav.height - 16 : implicitHeight)
                MenuItem { implicitHeight: theme.controlHeight; text: qsTr("采集设置"); icon.source: "qrc:/qml/icons/settings.svg"; onTriggered: nav.settingsRequested() }
                MenuItem { implicitHeight: theme.controlHeight; text: nav.fullscreen ? qsTr("退出全屏") : qsTr("全屏"); icon.source: "qrc:/qml/icons/" + (nav.fullscreen ? "restore" : "fullscreen") + ".svg"; onTriggered: nav.fullscreenRequested() }
                MenuItem { objectName: "boardIdentityMenuItem"; implicitHeight: theme.controlHeight; text: qsTr("板卡身份"); onTriggered: nav.boardIdentityRequested() }
                MenuSeparator { }
                MenuItem { implicitHeight: theme.controlHeight; text: qsTr("自动适配") + (ctrl.uiDensity === "auto" ? " ✓" : ""); onTriggered: ctrl.uiDensity = "auto" }
                MenuItem { implicitHeight: theme.controlHeight; text: qsTr("桌面紧凑") + (ctrl.uiDensity === "desktop" ? " ✓" : ""); onTriggered: ctrl.uiDensity = "desktop" }
                MenuItem { implicitHeight: theme.controlHeight; text: qsTr("触摸大按钮") + (ctrl.uiDensity === "touch" ? " ✓" : ""); onTriggered: ctrl.uiDensity = "touch" }
                MenuSeparator { }
                MenuItem { implicitHeight: theme.controlHeight; text: ctrl.themeDark ? qsTr("浅色主题") : qsTr("深色主题"); icon.source: "qrc:/qml/icons/moon.svg"; onTriggered: ctrl.themeDark = !ctrl.themeDark }
                MenuItem { implicitHeight: theme.controlHeight; text: ctrl.language === "en" ? "中文" : "English"; icon.source: "qrc:/qml/icons/language.svg"; onTriggered: ctrl.language = ctrl.language === "en" ? "zh" : "en" }
            }
        }
    }
    Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; height: 1; color: theme.borderLight }
    Popup {
        enter: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 160; easing.type: Easing.OutCubic }
            NumberAnimation { property: "scale"; from: 0.98; to: 1; duration: 160; easing.type: Easing.OutCubic }
        }
        exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 100 } }
        id: statusPopup
        objectName: "statusPopup"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(600, parent ? parent.width - 32 : 600)
        height: Math.min(360, parent ? parent.height - 32 : 360)
        modal: true
        focus: true
        padding: 16
        ColumnLayout {
            anchors.fill: parent
            spacing: 12
            Label { text: nav.hasError ? qsTr("异常详情") : nav.runText; font.bold: true; font.pixelSize: 18; color: nav.hasError ? theme.error : theme.textMain }
            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth
                Label { width: parent.width; text: nav.noticeText.length ? nav.noticeText : ctrl.statusText; wrapMode: Text.WrapAnywhere }
            }
            TouchButton { text: qsTr("关闭"); Layout.alignment: Qt.AlignRight; onClicked: statusPopup.close() }
        }
    }
}

