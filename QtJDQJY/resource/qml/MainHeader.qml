// 作者 Liangjie，2026-11-26。品牌、导航和账号操作共用紧凑的返回入口和账户操作。
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "common"

Rectangle {
    id: header
    property bool touchMode: false
    property bool settingsAllowed: false
    property bool homeOpen: true
    property real topCornerRadius: 0
    property int currentPage: 0
    property bool loggedIn: false
    property string accountName: ""
    property string accountRole: ""
    property string displayMode: "auto"
    /** @brief 试验运行中执行退出类操作前的确认文字。 */
    property string busyPrompt: ""
    signal pageRequested(int index)
    signal homeRequested()
    signal displayModeRequested(string mode)
    signal logRequested()
    signal loginRequested()
    signal logoutConfirmed()
    /** @brief 用户在“试验进行中”确认框里选择继续。 */
    signal busyActionConfirmed()

    /** @brief 弹出“试验进行中”确认框；只有工位在运行时才由主窗口调用。 */
    function confirmWhileBusy(prompt) {
        busyPrompt = prompt
        busyDialog.open()
    }
    UiMetrics { id: metrics; touch: header.touchMode }

    component AccountMenuItem: MenuItem {
        id: entry
        implicitHeight: entry.enabled ? metrics.navigationHeight : metrics.controlHeight
        leftPadding: metrics.gap
        rightPadding: metrics.gap
        spacing: metrics.gap
        font.pixelSize: entry.enabled ? metrics.bodySize : metrics.captionSize
        font.bold: entry.checked
        palette.windowText: !entry.enabled ? metrics.secondaryText
                            : entry.checked ? metrics.accent : metrics.text
        background: Rectangle {
            visible: entry.enabled
            radius: metrics.controlRadius
            color: entry.checked ? (metrics.dark ? "#203d5c" : "#edf3f8")
                                 : metrics.dark ? "#0b1626" : "#ffffff"
            border.color: entry.highlighted || entry.checked || entry.visualFocus ? metrics.accent : metrics.border
        }
    }

    color: metrics.card
    topLeftRadius: header.topCornerRadius
    topRightRadius: header.topCornerRadius
    gradient: Gradient {
        orientation: Gradient.Horizontal
        GradientStop { position: 0; color: header.homeOpen && metrics.dark ? "#102c47" : metrics.surface }
        GradientStop { position: 1; color: metrics.surface }
    }

    Canvas {
        visible: header.homeOpen && metrics.dark && header.width >= 700
        width: Math.min(310, header.width * 0.31)
        height: parent.height
        x: parent.width * 0.44
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.clearRect(0, 0, width, height)
            ctx.strokeStyle = "#275572"
            ctx.fillStyle = "#34708c"
            ctx.lineWidth = 1
            for (let i = 0; i < 4; ++i) {
                const startX = width * (0.05 + i * 0.13)
                const endX = width * (0.55 + i * 0.095)
                const startY = height * (0.80 + i * 0.04)
                const endY = height * (0.27 + i * 0.125)
                ctx.beginPath()
                ctx.moveTo(startX, startY)
                ctx.lineTo(startX + 25, startY)
                ctx.lineTo(startX + 45, endY)
                ctx.lineTo(endX, endY)
                ctx.stroke()
                ctx.beginPath()
                ctx.arc(endX, endY, 2.4, 0, Math.PI * 2)
                ctx.fill()
            }
        }
    }

    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: metrics.border
    }
    Label {
        visible: !header.homeOpen
        anchors.centerIn: parent
        width: Math.max(0, header.width - 2 * (3 * metrics.gap
                                               + Math.max(homeButton.width, account.width)))
        horizontalAlignment: Text.AlignHCenter
        text: (["实验工作台", "校验报告", "型号管理", "测试案例", "系统设置", "通信日志"][header.currentPage] || "")
        color: metrics.text
        font.pixelSize: metrics.titleSize + 3
        font.bold: true
        elide: Text.ElideRight
    }
    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: header.homeOpen ? 19 : metrics.gap * 2
        anchors.rightMargin: header.homeOpen ? 19 : metrics.gap * 2
        spacing: metrics.gap
        IndustrialButton {
            id: homeButton
            visible: !header.homeOpen
            touchMode: header.touchMode
            text: "返回首页"
            icon.source: "../icons/nav-home.svg"
            onClicked: header.homeRequested()
        }
        Label {
            Layout.fillWidth: true
            text: header.homeOpen ? "继电器智能校验装置" : ""
            color: metrics.text
            font.pixelSize: header.homeOpen ? Math.max(20, Math.min(34, header.width * 0.02)) : metrics.titleSize + 3
            font.bold: true
            elide: Text.ElideRight
        }
        IndustrialButton {
            id: account
            touchMode: header.touchMode
            text: header.loggedIn ? header.accountName : "登录"
            readonly property bool compactAccount: accountText.advanceWidth + 2 * metrics.controlPadding
                + metrics.controlIconSize + metrics.controlSpacing > header.width * 0.27
            display: compactAccount ? AbstractButton.IconOnly : AbstractButton.TextBesideIcon
            Accessible.name: text + "，账户与显示设置"
            ToolTip.visible: compactAccount && hovered
            ToolTip.text: text
            TextMetrics { id: accountText; font: account.font; text: account.text }
            icon.source: "../icons/nav-users.svg"
            onClicked: {
                if (header.loggedIn) accountMenu.open()
                else header.loginRequested()
            }
            Menu {
                id: accountMenu
                popupType: Popup.Item
                x: account.width - width
                y: account.height
                width: 206
                padding: 5
                palette.mid: metrics.border
                background: IndustrialSurface {
                    touchMode: header.touchMode
                    color: metrics.card
                }
                AccountMenuItem {
                    enabled: false
                    text: header.accountName + " · " + header.accountRole
                }
                MenuSeparator {}
                AccountMenuItem {
                    text: "通信日志"
                    onTriggered: header.logRequested()
                }
                MenuSeparator {}
                AccountMenuItem { enabled: false; text: "显示模式" }
                AccountMenuItem {
                    text: "自动"
                    checkable: true
                    checked: header.displayMode === "auto"
                    onTriggered: header.displayModeRequested("auto")
                }
                AccountMenuItem {
                    text: "触摸"
                    checkable: true
                    checked: header.displayMode === "touch"
                    onTriggered: header.displayModeRequested("touch")
                }
                AccountMenuItem {
                    text: "桌面"
                    checkable: true
                    checked: header.displayMode === "desktop"
                    onTriggered: header.displayModeRequested("desktop")
                }
                MenuSeparator {}
                AccountMenuItem {
                    text: "退出登录"
                    icon.source: "../icons/logout.svg"
                    onTriggered: logoutDialog.open()
                }
            }
        }
    }
    ActionDialog {
        id: logoutDialog
        touchMode: header.touchMode
        popupType: Popup.Item
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        width: Math.min(360, parent.width - 24)
        title: "退出登录"
        confirmText: "退出登录"
        confirmIcon: Qt.resolvedUrl("../icons/logout.svg")
        contentItem: Label { text: "确定要退出当前登录吗？"; wrapMode: Text.Wrap }
        onAccepted: header.logoutConfirmed()
    }
    ActionDialog {
        id: busyDialog
        // 自动化测试按这个名字找到确认框，验证关窗/退出登录前的拦截。
        objectName: "busyConfirmDialog"
        touchMode: header.touchMode
        popupType: Popup.Item
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        width: Math.min(400, parent.width - 24)
        title: "试验进行中"
        confirmText: "继续退出"
        contentItem: Label { text: header.busyPrompt; wrapMode: Text.Wrap }
        onAccepted: header.busyActionConfirmed()
    }
}
