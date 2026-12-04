// 作者 Liangjie，2026-11-26。用户列表支持触摸滚动和页内删除确认。
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "common"

Rectangle {
    id: page
    property bool touchMode: false
    property var form
    signal saveRequested(int id, string username, string name, string password, string role)
    onFormChanged: feedback = ""
    property var users: []
    readonly property bool tableLayout: width >= 800
    property string feedback: ""
    signal addRequested()
    signal editRequested(int id)
    signal deleteConfirmed(int id)
    UiMetrics { id: metrics; touch: page.touchMode }
    KeyboardAvoidance {
        id: keyboard
        target: page
        enabled: page.visible && Boolean(page.form)
    }
    color: metrics.surface
    ActionDialog {
        id: confirm
        touchMode: page.touchMode
        property var account
        anchors.centerIn: parent
        width: Math.min(400, page.width - 16)
        title: "删除用户"
        modal: true
        confirmText: "删除"
        destructive: true
        onAccepted: if (account) page.deleteConfirmed(account.id)
        contentItem: Label {
            wrapMode: Text.WrapAnywhere
            text: confirm.account ? "确认删除用户「" + confirm.account.username + "」？" : ""
        }
    }
    ColumnLayout {
        visible: !page.form
        anchors.fill: parent
        anchors.margins: metrics.gap
        IndustrialPanel {
            Layout.fillWidth: true
            touchMode: page.touchMode
            RowLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    text: "用户管理"
                    color: metrics.text
                    font.pixelSize: metrics.titleSize
                    font.bold: true
                }
                IndustrialButton {
                    touchMode: page.touchMode
                    primary: true
                    text: "添加"
                    icon.source: "data:image/svg+xml," + encodeURIComponent(
                        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24">'
                        + '<path d="M12 5v14M5 12h14" fill="none" stroke="black"'
                        + ' stroke-width="2" stroke-linecap="round"/></svg>')
                    Layout.minimumHeight: metrics.controlHeight
                    onClicked: page.addRequested()
                }
            }
            GridLayout {
                Layout.fillWidth: true
                visible: page.tableLayout && page.users.length > 0
                columns: 5
                columnSpacing: metrics.gap
                uniformCellWidths: true
                Repeater {
                    model: ["账号", "显示名称", "角色", "最近登录", "操作"]
                    Label {
                        required property string modelData
                        Layout.fillWidth: true
                        text: modelData
                        color: metrics.secondaryText
                        font.bold: true
                    }
                }
            }
        }
        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            model: page.users
            spacing: metrics.gap
            clip: true
            ScrollBar.vertical: ScrollBar {}
            delegate: Frame {
                id: row
                required property var modelData
                width: list.width
                padding: metrics.gap
                background: IndustrialSurface { touchMode: page.touchMode }
                contentItem: GridLayout {
                    width: row.availableWidth
                    columns: page.tableLayout ? 5 : 2
                    uniformCellWidths: true
                    columnSpacing: metrics.gap
                    rowSpacing: metrics.gap
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: row.modelData.username
                        color: metrics.text
                        font.bold: true
                        wrapMode: Text.WrapAnywhere
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: row.modelData.name
                        color: metrics.text
                        wrapMode: Text.WrapAnywhere
                    }
                    Item {
                        Layout.fillWidth: true
                        implicitHeight: roleBadge.implicitHeight
                        ResultBadge {
                            id: roleBadge
                            anchors.verticalCenter: parent.verticalCenter
                            touchMode: page.touchMode
                            text: row.modelData.role
                            tone: row.modelData.role === "管理员" ? "active" : "neutral"
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WrapAnywhere
                        Layout.minimumWidth: 0
                        text: (page.tableLayout ? "" : "最近登录 ") + (row.modelData.lastLogin || "—")
                        color: metrics.secondaryText
                    }
                    RowLayout {
                        Layout.columnSpan: page.tableLayout ? 1 : 2
                        Layout.fillWidth: true
                        ResultBadge {
                            visible: row.modelData.username === "admin"
                            touchMode: page.touchMode
                            text: "内置账号"
                        }
                        IndustrialButton {
                            visible: row.modelData.username !== "admin"
                            touchMode: page.touchMode
                            text: "编辑"
                            display: page.tableLayout ? AbstractButton.IconOnly : AbstractButton.TextBesideIcon
                            icon.source: "../icons/action-edit.svg"
                            Accessible.name: text + " " + row.modelData.username
                            ToolTip.visible: page.tableLayout && hovered
                            ToolTip.text: text
                            enabled: row.modelData.editable
                            onClicked: page.editRequested(row.modelData.id)
                        }
                        IndustrialButton {
                            visible: row.modelData.username !== "admin"
                            touchMode: page.touchMode
                            text: "删除"
                            display: page.tableLayout ? AbstractButton.IconOnly : AbstractButton.TextBesideIcon
                            icon.source: "../icons/action-delete.svg"
                            Accessible.name: text + " " + row.modelData.username
                            ToolTip.visible: page.tableLayout && hovered
                            ToolTip.text: text
                            icon.color: enabled ? metrics.error : palette.buttonText
                            enabled: row.modelData.removable
                            onClicked: { confirm.account = row.modelData; confirm.open() }
                        }
                        Item { Layout.fillWidth: true }
                    }
                }
            }
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WrapAnywhere
            visible: text.length > 0
            text: page.feedback || (page.users.length ? "" : "暂无用户")
            color: metrics.secondaryText
        }
    }
    Loader {
        id: formLoader
        anchors.fill: parent
        anchors.margins: metrics.gap
        anchors.bottomMargin: metrics.gap + keyboard.inset
        active: Boolean(page.form)
        sourceComponent: ColumnLayout {
            id: editor
            Connections {
                target: keyboard
                function onInsetChanged() { Qt.callLater(editor.revealInput) }
            }
            function revealInput() {
                const field = accountField.activeFocus ? accountField : nameField.activeFocus ? nameField
                            : secretField.activeFocus ? secretField : null
                keyboard.reveal(field, scroll.contentItem as Flickable)
            }
            RowLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    elide: Text.ElideRight
                    text: page.form?.id < 0 ? "添加用户" : "编辑用户"
                    color: metrics.text
                    font.pixelSize: metrics.titleSize
                }
                IndustrialButton { touchMode: page.touchMode; text: "取消"; icon.source: dismissIcon; Layout.minimumHeight: metrics.controlHeight; onClicked: page.form = null }
                IndustrialButton {
                    touchMode: page.touchMode
                    primary: true
                    text: "保存"
                    icon.source: "../icons/check.svg"
                    Layout.minimumHeight: metrics.controlHeight
                    onClicked: page.saveRequested(page.form.id, accountField.text, nameField.text,
                                                  secretField.text, roleField.currentIndex === 1 ? "admin" : "operator")
                }
            }
            ScrollView {
                id: scroll
                clip: true
                onHeightChanged: Qt.callLater(editor.revealInput)
                onContentHeightChanged: Qt.callLater(editor.revealInput)
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ColumnLayout {
                    width: scroll.availableWidth
                    Label { text: "登录账号"; color: metrics.text }
                    IndustrialTextField {
                        id: accountField
                        touchMode: page.touchMode
                        Layout.fillWidth: true
                        Layout.preferredHeight: metrics.controlHeight
                        text: page.form?.username ?? ""
                        readOnly: (page.form?.id ?? -1) >= 0
                        Accessible.name: "登录账号"
                        onActiveFocusChanged: if (activeFocus) Qt.callLater(editor.revealInput)
                    }
                    Label { text: "显示名称"; color: metrics.text }
                    IndustrialTextField {
                        id: nameField
                        touchMode: page.touchMode
                        Layout.fillWidth: true
                        Layout.preferredHeight: metrics.controlHeight
                        text: page.form?.name ?? ""
                        Accessible.name: "显示名称"
                        onActiveFocusChanged: if (activeFocus) Qt.callLater(editor.revealInput)
                    }
                    Label { text: "密码"; color: metrics.text }
                    IndustrialTextField {
                        id: secretField
                        touchMode: page.touchMode
                        Layout.fillWidth: true
                        Layout.preferredHeight: metrics.controlHeight
                        placeholderText: page.form?.id < 0 ? "至少 6 位" : "留空则不修改"
                        echoMode: TextInput.Password
                        inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
                        Accessible.name: "密码"
                        onActiveFocusChanged: if (activeFocus) Qt.callLater(editor.revealInput)
                    }
                    Label { text: "角色"; color: metrics.text }
                    IndustrialComboBox {
                        id: roleField
                        touchMode: page.touchMode
                        Layout.fillWidth: true
                        Layout.preferredHeight: metrics.controlHeight
                        model: ["操作员", "管理员"]
                        currentIndex: page.form?.role === "admin" ? 1 : 0
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                visible: text.length > 0
                wrapMode: Text.WrapAnywhere
                color: metrics.secondaryText
                text: page.feedback
            }

        }
    }
}
