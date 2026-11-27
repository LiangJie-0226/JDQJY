// 作者 Liangjie，2026-11-26。案例编辑使用纵向表单，底部保留保存操作。
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Relay.Ui 1.0
import "common"

Rectangle {
    id: page
    property bool touchMode: false
    property string heading: ""
    property alias caseName: nameField.text
    property alias version: versionField.text
    property alias description: descriptionField.text
    property alias scope: scopeField.text
    property alias enabledCase: activeField.checked
    property string xmlName: ""
    property string errorText: ""
    property bool editing: true
    property string executionMode: ""
    property string executionVoltage: ""
    property bool stepUp: false
    readonly property bool compactEditor: keyboard.inset > 0 && height - keyboard.inset < 190
    signal xmlSelected(url path)
    signal clearRequested()
    signal saveRequested()
    signal cancelRequested()
    UiMetrics { id: metrics; touch: page.touchMode }
    readonly property Item focusedField: nameField.activeFocus ? nameField : versionField.activeFocus ? versionField
                                       : descriptionField.activeFocus ? descriptionField
                                       : scopeField.activeFocus ? scopeField : null
    KeyboardAvoidance {
        id: keyboard
        objectName: "testCaseKeyboardAvoidance"
        target: page
        enabled: page.focusedField !== null
        minimumVisibleHeight: 2 * metrics.controlHeight + 2 * metrics.gap + 6
        onInsetChanged: Qt.callLater(page.revealFocusedField)
    }
    Shortcut {
        sequences: [StandardKey.Cancel]
        enabled: page.visible && page.editing
        onActivated: page.cancelRequested()
    }
    color: metrics.surface

    function revealFocusedField() {
        const field = page.focusedField
        const caret = field === descriptionField ? descriptionField.cursorRectangle : undefined
        keyboard.reveal(field, scroll.contentItem as Flickable, caret)
    }

    component Field: IndustrialTextField {
        touchMode: page.touchMode
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredHeight: metrics.controlHeight
        readOnly: !page.editing
        onActiveFocusChanged: if (activeFocus) Qt.callLater(page.revealFocusedField)
    }
    component Caption: Label {
        color: metrics.secondaryText
        font.pixelSize: metrics.bodySize
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: metrics.gap
        anchors.bottomMargin: metrics.gap + keyboard.inset
        spacing: page.compactEditor ? 6 : metrics.gap
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: metrics.controlHeight
            visible: !page.compactEditor
            color: metrics.card
            Caption {
                anchors.fill: parent
                leftPadding: metrics.gap
                verticalAlignment: Text.AlignVCenter
                text: page.heading
                color: metrics.text
                font.pixelSize: metrics.titleSize
                font.bold: true
                elide: Text.ElideRight
            }
        }
        ScrollView {
            id: scroll
            onHeightChanged: Qt.callLater(page.revealFocusedField)
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ColumnLayout {
                width: scroll.availableWidth
                spacing: metrics.gap
                GridLayout {
                    id: identityFields
                    Layout.fillWidth: true
                    columns: width >= 420 ? 2 : 1
                    columnSpacing: metrics.gap
                    rowSpacing: metrics.gap
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        Layout.preferredWidth: 1
                        Caption { text: "案例名称" }
                        Field { id: nameField; Accessible.name: "案例名称" }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        Layout.preferredWidth: 1
                        Caption { text: "版本" }
                        Field { id: versionField; Accessible.name: "版本" }
                    }
                }
                Caption { text: "执行模式"; visible: !page.editing }
                Field {
                    visible: !page.editing
                    Layout.maximumWidth: identityFields.columns === 2 ? (identityFields.width - metrics.gap) / 2 : identityFields.width
                    text: page.executionMode || "—"
                    Accessible.name: "执行模式"
                }
                Caption { text: "描述" }
                IndustrialTextArea {
                    id: descriptionField
                    touchMode: page.touchMode
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.max(104, contentHeight + topPadding + bottomPadding)
                    Accessible.name: "描述"
                    readOnly: !page.editing
                    onActiveFocusChanged: if (activeFocus) Qt.callLater(page.revealFocusedField)
                    onCursorRectangleChanged: if (activeFocus) Qt.callLater(page.revealFocusedField)
                }
                Caption { text: "XML 范围说明" }
                Field { id: scopeField; Accessible.name: "XML 范围说明" }
                Caption { text: page.stepUp ? "步进电压范围（mV）" : "额定电压（mV）"; visible: !page.editing }
                Field {
                    visible: !page.editing
                    Layout.maximumWidth: identityFields.columns === 2 ? (identityFields.width - metrics.gap) / 2 : identityFields.width
                    text: page.executionVoltage || "—"
                    Accessible.name: page.stepUp ? "步进电压范围" : "额定电压"
                }
                RowLayout {
                    Layout.fillWidth: true
                    IndustrialCheckBox {
                        id: activeField
                        touchMode: page.touchMode
                        text: "启用"
                        enabled: page.editing
                        Layout.minimumHeight: metrics.controlHeight
                    }
                    Caption {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: "XML 文件：" + (page.xmlName || "无")
                        wrapMode: Text.WrapAnywhere
                    }
                }
                RowLayout {
                    visible: page.editing
                    IndustrialButton {
                        touchMode: page.touchMode
                        text: "选择 XML"
                        onClicked: {
                            const selected = IndustrialFilePicker.choose(page, IndustrialFilePicker.OpenFile,
                                                                         "选择 XML 文件", "", "XML 文件 (*.xml)", "")
                            if (String(selected).length > 0)
                                page.xmlSelected(selected)
                        }
                    }
                    IndustrialButton { touchMode: page.touchMode; text: "清除"; enabled: page.xmlName.length > 0; onClicked: page.clearRequested() }
                }
                Caption {
                    visible: page.errorText.length > 0
                    Layout.fillWidth: true
                    text: page.errorText
                    color: metrics.error
                    wrapMode: Text.WrapAnywhere
                }
            }
        }
        RowLayout {
            visible: page.editing
            Layout.alignment: Qt.AlignRight
            IndustrialButton { touchMode: page.touchMode; text: "取消"; onClicked: page.cancelRequested() }
            IndustrialButton {
                touchMode: page.touchMode
                primary: true
                text: "保存"
                icon.source: "../icons/check.svg"
                Layout.minimumHeight: metrics.controlHeight
                enabled: page.caseName.trim().length > 0
                onClicked: page.saveRequested()
            }
        }
    }
}
