// 作者 Liangjie，2026-11-26。案例编辑的表单独立滚动，操作集中在页头。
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
    property bool previewActionsEnabled: false
    property string executionMode: ""
    property string executionVoltage: ""
    property bool stepUp: false
    readonly property bool compactEditor: keyboard.inset > 0 && height - keyboard.inset < 190
    signal xmlSelected(url path)
    signal clearRequested()
    signal saveRequested()
    signal cancelRequested()
    signal downloadRequested()
    signal editRequested()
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
    component PreviewRow: GridLayout {
        id: detail
        required property string label
        property string value: ""
        Layout.fillWidth: true
        columns: width >= 320 ? 2 : 1
        columnSpacing: metrics.gap
        rowSpacing: 2
        Caption {
            Layout.preferredWidth: detail.columns === 2 ? 122 : -1
            text: detail.label
        }
        Label {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: detail.value.trim() || "—"
            color: metrics.text
            font.pixelSize: metrics.bodySize
            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: metrics.gap
        anchors.bottomMargin: metrics.gap + keyboard.inset
        spacing: page.compactEditor ? 6 : metrics.gap
        RowLayout {
            Layout.fillWidth: true
            visible: !page.compactEditor
            spacing: metrics.controlSpacing
            Caption {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: page.heading
                color: metrics.text
                font.pixelSize: metrics.titleSize
                font.bold: true
                elide: Text.ElideRight
            }
            IndustrialButton {
                visible: !page.editing
                enabled: page.previewActionsEnabled
                touchMode: page.touchMode
                text: "下载 XML"
                icon.source: "../icons/action-export.svg"
                onClicked: page.downloadRequested()
            }
            IndustrialButton {
                visible: !page.editing
                enabled: page.previewActionsEnabled
                touchMode: page.touchMode
                primary: true
                text: "编辑"
                icon.source: "../icons/action-edit.svg"
                onClicked: page.editRequested()
            }
            IndustrialButton {
                visible: page.editing
                touchMode: page.touchMode
                text: "取消"
                icon.source: dismissIcon
                onClicked: page.cancelRequested()
            }
            IndustrialButton {
                visible: page.editing
                touchMode: page.touchMode
                primary: true
                text: "保存"
                icon.source: "../icons/check.svg"
                enabled: page.caseName.trim().length > 0
                onClicked: page.saveRequested()
            }
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            visible: !page.compactEditor
            color: metrics.border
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
                IndustrialPanel {
                    Layout.fillWidth: true
                    visible: !page.editing
                    touchMode: page.touchMode
                    heading: "基本信息"
                    PreviewRow { label: "案例名称"; value: page.caseName }
                    PreviewRow { label: "版本"; value: page.version }
                    PreviewRow { label: "执行模式"; value: page.executionMode }
                    PreviewRow { label: "状态"; value: page.enabledCase ? "启用" : "停用" }
                    PreviewRow { label: "描述"; value: page.description }
                }
                IndustrialPanel {
                    Layout.fillWidth: true
                    visible: !page.editing
                    touchMode: page.touchMode
                    heading: "执行参数"
                    PreviewRow {
                        label: page.stepUp ? "步进电压范围（mV）" : "额定电压（mV）"
                        value: page.executionVoltage
                    }
                }
                IndustrialPanel {
                    Layout.fillWidth: true
                    visible: !page.editing
                    touchMode: page.touchMode
                    heading: "XML 文件"
                    PreviewRow { label: "文件名"; value: page.xmlName }
                    PreviewRow { label: "XML 范围说明"; value: page.scope }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    visible: page.editing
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
                    Caption { text: "描述" }
                    IndustrialTextArea {
                        id: descriptionField
                        touchMode: page.touchMode
                        Layout.fillWidth: true
                        // 短屏减少空白，长描述仍随内容展开，由表单统一滚动。
                        Layout.preferredHeight: Math.max(page.height < metrics.controlHeight * 16 ? metrics.controlHeight * 2 : 104,
                                                         contentHeight + topPadding + bottomPadding)
                        Accessible.name: "描述"
                        readOnly: !page.editing
                        onActiveFocusChanged: if (activeFocus) Qt.callLater(page.revealFocusedField)
                        onCursorRectangleChanged: if (activeFocus) Qt.callLater(page.revealFocusedField)
                    }
                    Caption { text: "XML 范围说明" }
                    Field { id: scopeField; Accessible.name: "XML 范围说明" }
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
                            icon.source: folderIcon
                            onClicked: {
                                const selected = IndustrialFilePicker.choose(page, IndustrialFilePicker.OpenFile,
                                                                             "选择 XML 文件", "", "XML 文件 (*.xml)", "")
                                if (String(selected).length > 0)
                                    page.xmlSelected(selected)
                            }
                        }
                        IndustrialButton {
                            touchMode: page.touchMode
                            text: "清除"
                            icon.source: dismissIcon
                            enabled: page.xmlName.length > 0
                            onClicked: page.clearRequested()
                        }
                    }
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
    }
}
