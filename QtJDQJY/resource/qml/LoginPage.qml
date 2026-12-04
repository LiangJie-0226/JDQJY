// 作者 Liangjie，2026-11-26。登录界面使用现有认证服务处理账号和权限。
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Window
import "common"

Rectangle {
    id: page
    property bool touchMode: false
    implicitHeight: body.implicitHeight + login.implicitHeight + form.spacing + 48
    UiMetrics { id: metrics; touch: page.touchMode }
    property alias username: account.text
    property alias remember: rememberAccount.checked
    property rect keyboardBounds
    readonly property real keyboardInset: keyboard.inset
    KeyboardAvoidance {
        id: keyboard
        target: page
        bounds: page.keyboardBounds
        enabled: account.activeFocus || password.activeFocus
        minimumVisibleHeight: 2 * metrics.controlHeight + 2 * metrics.gap + 6
    }
    onKeyboardInsetChanged: Qt.callLater(revealInput)

    function revealInput() {
        const field = errorText.length > 0 ? loginError
                    : password.activeFocus ? password : account.activeFocus ? account : null
        keyboard.reveal(field, scroll.contentItem as Flickable)
    }

    property string errorText: ""
    onErrorTextChanged: {
        if (errorText.length > 0) {
            Qt.inputMethod.hide()
            Qt.callLater(revealInput)
        }
    }
    signal loginRequested(string username, string password, bool remember)

    color: metrics.canvas
    Binding {
        target: page.Window.window
        property: "color"
        value: page.color
        when: page.Window.window !== null
    }

    component LoginField: IndustrialTextField {
        touchMode: page.touchMode
        Layout.fillWidth: true
        Layout.minimumHeight: metrics.controlHeight
        leftPadding: 12
        onActiveFocusChanged: {
            if (activeFocus) {
                page.errorText = ""
                Qt.callLater(page.revealInput)
            }
        }
        onYChanged: if (activeFocus) Qt.callLater(page.revealInput)
    }

    function submit() {
        if (!login.enabled)
            return
        errorText = ""
        loginRequested(account.text, password.text, rememberAccount.checked)
    }

    Rectangle {
        anchors.fill: parent
        anchors.margins: 8
        radius: 12
        color: metrics.surface
        border.color: metrics.border
        visible: page.keyboardInset === 0
    }
    ColumnLayout {
        id: form
        readonly property bool shortWindow: page.height < 500
        readonly property int margin: page.keyboardInset > 0 || shortWindow ? metrics.gap : 24
        width: Math.max(0, Math.min(428, page.width - margin * 2))
        height: Math.max(0, Math.min(body.implicitHeight + login.implicitHeight + spacing,
                                    page.height - page.keyboardInset - margin * 2))
        x: (page.width - width) / 2
        y: (page.height - page.keyboardInset - height) / 2
        spacing: metrics.gap
        ScrollView {
            id: scroll
            onHeightChanged: Qt.callLater(page.revealInput)
            onContentHeightChanged: Qt.callLater(page.revealInput)
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

            ColumnLayout {
                id: body
                width: scroll.availableWidth
                spacing: form.shortWindow ? 6 : 12

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    visible: page.keyboardInset === 0
                    Image {
                        source: "../icons/tab-task.svg"
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: form.shortWindow ? 36 : 48
                        Layout.preferredHeight: form.shortWindow ? 36 : 48
                    }
                    Label {
                        text: "继电器智能校验装置"
                        color: metrics.text
                        font.pixelSize: 21
                        font.bold: true
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                    }
                }
                IndustrialPanel {
                    Layout.fillWidth: true
                    touchMode: page.touchMode
                    Label {
                        text: "账号"
                        color: metrics.secondaryText
                        visible: page.keyboardInset === 0
                    }
                    LoginField {
                        id: account
                        placeholderText: "账号"
                        Accessible.name: "账号"
                        onAccepted: password.forceActiveFocus()
                        onTextEdited: page.errorText = ""
                    }
                    Label {
                        text: "密码"
                        color: metrics.secondaryText
                        visible: page.keyboardInset === 0
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        onYChanged: if (password.activeFocus) Qt.callLater(page.revealInput)
                        LoginField {
                            id: password
                            placeholderText: "密码"
                            Accessible.name: "密码"
                            echoMode: showPassword.checked ? TextInput.Normal : TextInput.Password
                            inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
                            onAccepted: page.submit()
                            onTextEdited: page.errorText = ""
                        }
                        IndustrialButton {
                            id: showPassword
                            touchMode: page.touchMode
                            text: checked ? "隐藏密码" : "显示密码"
                            Accessible.name: text
                            display: AbstractButton.IconOnly
                            icon.source: checked ? "../icons/eye-open.svg" : "../icons/eye-closed.svg"
                            checkable: true
                            Layout.preferredWidth: metrics.controlHeight
                            ToolTip.visible: hovered
                            ToolTip.text: text
                        }
                    }
                    IndustrialCheckBox {
                        id: rememberAccount
                        touchMode: page.touchMode
                        text: "记住账号"
                        Layout.minimumHeight: metrics.navigationHeight
                    }
                    Label {
                        id: loginError
                        onHeightChanged: if (visible) Qt.callLater(page.revealInput)
                        onYChanged: if (visible) Qt.callLater(page.revealInput)
                        visible: text.length > 0
                        text: page.errorText
                        color: metrics.error
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                    }
                }

            }
        }

        IndustrialButton {
            id: login
            touchMode: page.touchMode
            primary: true
            text: "登录"
            icon.source: "../icons/check.svg"
            Layout.fillWidth: true
            Layout.minimumHeight: metrics.controlHeight
            enabled: account.text.trim().length > 0 && password.length > 0
            onClicked: page.submit()
        }
    }
}
