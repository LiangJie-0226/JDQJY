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
    property Item focusedParameter: null
    readonly property var modes: ["RATED", "AGING", "STEP_UP"]
    property var executionDraft: defaultExecution()
    signal modeChanged()

    function defaultExecution() {
        return { mode: "RATED", ratedVoltageMv: 24000, cycleCount: 1, cycleDelayMs: 3000,
                 startVoltageMv: 10000, maxVoltageMv: 29000, stepVoltageMv: 500 }
    }

    function setExecutionValue(key, value) {
        const draft = Object.assign({}, executionDraft)
        draft[key] = value
        executionDraft = draft
    }

    property string executionMode: ""
    property var executionParameters: []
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
                                       : scopeField.activeFocus ? scopeField : page.focusedParameter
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
    component Parameter: ColumnLayout {
        id: parameter
        required property string label
        required property string parameterKey
        property int minimum: 1
        property int maximum: 60000
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 1
        Caption { text: parameter.label }
        Field {
            id: input
            onActiveFocusChanged: {
                if (activeFocus) {
                    page.focusedParameter = input
                    Qt.callLater(page.revealFocusedField)
                } else if (page.focusedParameter === input) {
                    page.focusedParameter = null
                }
            }
            Accessible.name: parameter.label
            text: String(page.executionDraft[parameter.parameterKey])
            inputMethodHints: Qt.ImhDigitsOnly
            validator: IntValidator { bottom: parameter.minimum; top: parameter.maximum }
            onTextEdited: page.setExecutionValue(parameter.parameterKey, text)
        }
    }
    component Caption: Label {
        color: metrics.secondaryText
        font.pixelSize: metrics.bodySize
    }
    component PreviewGroup: ColumnLayout {
        id: group
        required property string heading
        default property alias entries: rows.data
        Layout.fillWidth: true
        spacing: metrics.gap
        RowLayout {
            spacing: metrics.gap
            Rectangle {
                Layout.preferredWidth: 4
                Layout.preferredHeight: groupTitle.implicitHeight
                color: metrics.accent
            }
            Label {
                id: groupTitle
                text: group.heading
                color: metrics.text
                font.pixelSize: metrics.titleSize
                font.bold: true
            }
        }
        ColumnLayout {
            id: rows
            Layout.fillWidth: true
            spacing: 0
        }
    }

    component PreviewRow: Item {
        id: detail
        required property string label
        property string value: ""
        property bool enabledStatus: false
        readonly property real labelWidth: Math.min(width * 0.45, Math.max(94, width * 0.21))
        implicitHeight: Math.ceil(Math.max(labelCell.contentHeight, valueCell.contentHeight)) + 2 * metrics.gap
        Layout.fillWidth: true

        Caption {
            id: labelCell
            width: detail.labelWidth
            height: detail.height
            padding: metrics.gap
            verticalAlignment: Text.AlignVCenter
            text: detail.label
            wrapMode: Text.WrapAnywhere
            background: Rectangle { color: metrics.card; border.color: metrics.border }
        }
        Label {
            id: valueCell
            x: detail.labelWidth
            width: detail.width - x
            height: detail.height
            padding: metrics.gap
            verticalAlignment: Text.AlignVCenter
            text: (detail.enabledStatus ? "●  " : "") + (detail.value.trim() || "—")
            color: metrics.text
            font.pixelSize: metrics.bodySize
            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
            background: Rectangle { color: metrics.surface; border.color: metrics.border }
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
                PreviewGroup {
                    visible: !page.editing
                    heading: "基本信息"
                    PreviewRow { label: "案例名称"; value: page.caseName }
                    PreviewRow { label: "版本"; value: /^v/i.test(page.version) ? page.version : "v" + page.version }
                    PreviewRow { label: "执行模式"; value: page.executionMode }
                    PreviewRow { label: "状态"; value: page.enabledCase ? "启用" : "停用"; enabledStatus: page.enabledCase }
                    PreviewRow { label: "描述"; value: page.description }
                }
                PreviewGroup {
                    visible: !page.editing
                    heading: "执行参数"
                    PreviewRow {
                        visible: page.executionParameters.length === 0
                        label: "执行参数"
                        value: "—"
                    }
                    Repeater {
                        model: page.executionParameters
                        PreviewRow {
                            required property var modelData
                            label: modelData.label
                            value: modelData.value
                        }
                    }
                }
                PreviewGroup {
                    visible: !page.editing
                    heading: "XML 文件"
                    PreviewRow { label: "文件名"; value: page.xmlName }
                    PreviewRow { label: "范围"; value: page.scope }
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
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.preferredWidth: 1
                            Caption { text: "执行模式" }
                            IndustrialComboBox {
                                touchMode: page.touchMode
                                Layout.fillWidth: true
                                Accessible.name: "执行模式"
                                model: ["额定电压综合测试", "老化测试", "步进升压测试"]
                                currentIndex: page.modes.indexOf(page.executionDraft.mode)
                                onActivated: index => {
                                    const selectedMode = page.modes[index]
                                    if (selectedMode !== page.executionDraft.mode) {
                                        page.setExecutionValue("mode", selectedMode)
                                        page.modeChanged()
                                    }
                                }
                            }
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
                    GridLayout {
                        Layout.fillWidth: true
                        columns: width >= 420 ? 2 : 1
                        columnSpacing: metrics.gap
                        rowSpacing: metrics.gap
                        Parameter { label: "额定电压（mV）"; parameterKey: "ratedVoltageMv"; visible: page.executionDraft.mode !== "STEP_UP" }
                        Parameter { label: "轮次"; parameterKey: "cycleCount"; maximum: 65535; visible: page.executionDraft.mode === "AGING" }
                        Parameter { label: "轮间隔（ms）"; parameterKey: "cycleDelayMs"; minimum: 0; maximum: 120000; visible: page.executionDraft.mode === "AGING" }
                        Parameter { label: "起始电压（mV）"; parameterKey: "startVoltageMv"; minimum: 0; visible: page.executionDraft.mode === "STEP_UP" }
                        Parameter { label: "最高电压（mV）"; parameterKey: "maxVoltageMv"; visible: page.executionDraft.mode === "STEP_UP" }
                        Parameter { label: "步长（mV）"; parameterKey: "stepVoltageMv"; visible: page.executionDraft.mode === "STEP_UP" }
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: metrics.controlSpacing
                        IndustrialCheckBox {
                            id: activeField
                            touchMode: page.touchMode
                            text: "启用"
                            enabled: page.editing
                            height: metrics.controlHeight
                        }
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
                            text: "清除附加 XML"
                            icon.source: dismissIcon
                            visible: page.xmlName.length > 0
                            onClicked: page.clearRequested()
                        }
                        Caption {
                            width: Math.min(implicitWidth, parent.width)
                            height: metrics.controlHeight
                            verticalAlignment: Text.AlignVCenter
                            text: page.xmlName || "XML 文件：无"
                            elide: Text.ElideRight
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
        RowLayout {
            Layout.fillWidth: true
            visible: page.editing && !page.compactEditor
            spacing: metrics.controlSpacing
            Item { Layout.fillWidth: true }
            IndustrialButton {
                touchMode: page.touchMode
                text: "取消"
                icon.source: dismissIcon
                onClicked: page.cancelRequested()
            }
            IndustrialButton {
                touchMode: page.touchMode
                primary: true
                text: "保存"
                icon.source: "../icons/check.svg"
                enabled: page.caseName.trim().length > 0 && page.version.trim().length > 0
                onClicked: page.saveRequested()
            }
        }
    }
}
