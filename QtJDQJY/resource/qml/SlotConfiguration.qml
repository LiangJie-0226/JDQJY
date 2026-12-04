// 作者 Liangjie，2026-11-26。工位配置与预览并排，窄屏时可纵向滚动。
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "common"

Rectangle {
    id: page
    property bool touchMode: false
    property int slotNumber: 0
    property int initialModel: -1
    property int initialCase: -1
    property var models: []
    property alias serial: dut.text
    property string preview: ""
    property var previewParameters: []
    implicitHeight: editorGrid.implicitHeight + titleLabel.implicitHeight
                    + actionRow.implicitHeight + 5 * metrics.gap
    property bool profileValid: false
    readonly property int modelId: modelPicker.currentValue ?? -1
    readonly property int caseId: casePicker.currentValue ?? -1
    property rect keyboardBounds
    signal dismissKeyboardRequested()
    signal selectionChanged()
    signal cancelRequested()
    signal saveRequested()
    UiMetrics { id: metrics; touch: page.touchMode }
    color: "transparent"
    Accessible.name: "工位配置"
    readonly property real keyboardInset: keyboard.inset
    readonly property bool compactEditor: keyboardInset > 0 && height - keyboardInset < 190
    KeyboardAvoidance {
        id: keyboard
        target: page
        bounds: page.keyboardBounds
        enabled: dut.activeFocus
        minimumVisibleHeight: 2 * metrics.controlHeight + 2 * metrics.gap + 6
    }

    function revealSerial() {
        if (dut.activeFocus)
            keyboard.reveal(dut, scroll.contentItem as Flickable)
    }
    onKeyboardInsetChanged: Qt.callLater(revealSerial)

    onModelIdChanged: selectionChanged()
    onCaseIdChanged: selectionChanged()
    function resetSelection() {
        modelPicker.currentIndex = Math.max(0, modelPicker.indexOfValue(initialModel))
        casePicker.currentIndex = Math.max(0, casePicker.indexOfValue(initialCase))
        const viewport = scroll.contentItem as Flickable
        if (viewport)
            viewport.contentY = viewport.originY
    }

    Component.onCompleted: resetSelection()

    component ConfigField: Frame {
        id: field
        property string label: ""
        property string iconName: ""
        default property alias inputContent: fieldBody.data
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        padding: metrics.gap
        background: IndustrialSurface { touchMode: page.touchMode }
        contentItem: RowLayout {
            spacing: metrics.gap
            Image {
                source: "../icons/" + field.iconName
                Layout.preferredWidth: metrics.controlIconSize
                Layout.preferredHeight: metrics.controlIconSize
                fillMode: Image.PreserveAspectFit
            }
            ColumnLayout {
                id: fieldBody
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 4
                Label {
                    text: field.label
                    color: metrics.text
                    font.pixelSize: metrics.bodySize
                }
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 2 * metrics.gap
        anchors.bottomMargin: metrics.gap + page.keyboardInset
        spacing: page.compactEditor ? 6 : metrics.gap
        Label {
            id: titleLabel
            visible: !page.compactEditor
            text: "工位配置 #" + String(page.slotNumber).padStart(2, "0")
            color: metrics.text
            font.pixelSize: metrics.titleSize
            font.bold: true
        }
        ScrollView {
            id: scroll
            onHeightChanged: Qt.callLater(page.revealSerial)
            onContentHeightChanged: Qt.callLater(page.revealSerial)
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            GridLayout {
                id: editorGrid
                width: scroll.availableWidth
                columns: width >= 580 ? 2 : 1
                uniformCellWidths: true
                columnSpacing: metrics.gap
                rowSpacing: metrics.gap
                IndustrialPanel {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.alignment: Qt.AlignTop
                    touchMode: page.touchMode
                    heading: "试验配置"
                    iconName: "nav-config.svg"
                    ConfigField {
                        label: "继电器型号"
                        iconName: "tab-relay.svg"
                        IndustrialComboBox {
                            id: modelPicker
                            Accessible.name: "继电器型号"
                            touchMode: page.touchMode
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.preferredHeight: metrics.controlHeight
                            model: page.models
                            textRole: "label"
                            valueRole: "id"
                        }
                    }
                    ConfigField {
                        label: "测试案例"
                        iconName: "home-layers.svg"
                        IndustrialComboBox {
                            id: casePicker
                            Accessible.name: "测试案例"
                            touchMode: page.touchMode
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.preferredHeight: metrics.controlHeight
                            model: page.models[modelPicker.currentIndex]?.cases ?? []
                            textRole: "label"
                            valueRole: "id"
                        }
                    }
                    ConfigField {
                        label: "DUT 序列号"
                        iconName: "tab-task.svg"
                        IndustrialTextField {
                            id: dut
                            touchMode: page.touchMode
                            Layout.fillWidth: true
                            Layout.preferredHeight: metrics.controlHeight
                            placeholderText: "扫码或输入 DUT 序列号"
                            Accessible.name: "DUT 序列号"
                            onActiveFocusChanged: if (activeFocus) Qt.callLater(page.revealSerial)
                            onAccepted: page.dismissKeyboardRequested()
                        }
                    }
                }
                IndustrialPanel {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.alignment: Qt.AlignTop
                    touchMode: page.touchMode
                    heading: "配置预览"
                    iconName: "tab-report.svg"
                    Frame {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        padding: 1
                        background: IndustrialSurface { touchMode: page.touchMode }
                        contentItem: ColumnLayout {
                            spacing: 0
                            Repeater {
                                model: [
                                    {label: "工位编号", value: "#" + String(page.slotNumber).padStart(2, "0")},
                                    {label: "继电器型号", value: modelPicker.currentText},
                                    {label: "测试案例", value: casePicker.currentText},
                                    {label: "DUT 序列号", value: page.serial.trim()}
                                ]
                                delegate: Rectangle {
                                    id: previewRow
                                    required property var modelData
                                    required property int index
                                    Layout.fillWidth: true
                                    implicitHeight: previewContent.implicitHeight + 2 * metrics.gap
                                    color: previewRow.index % 2 === 0 ? metrics.card : metrics.surface
                                    Rectangle {
                                        anchors.bottom: parent.bottom
                                        width: parent.width
                                        height: 1
                                        color: metrics.border
                                    }
                                    RowLayout {
                                        id: previewContent
                                        anchors.fill: parent
                                        anchors.margins: metrics.gap
                                        Label {
                                            text: previewRow.modelData.label
                                            color: metrics.secondaryText
                                            font.pixelSize: metrics.captionSize
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            Layout.minimumWidth: 0
                                            text: previewRow.modelData.value || "—"
                                            color: metrics.text
                                            font.pixelSize: metrics.captionSize
                                            horizontalAlignment: Text.AlignRight
                                            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                        }
                                    }
                                }
                            }
                        }
                    }
                    Repeater {
                        model: page.previewParameters
                        delegate: RowLayout {
                            id: parameter
                            required property var modelData
                            Layout.fillWidth: true
                            Label {
                                text: parameter.modelData.label
                                color: metrics.secondaryText
                                font.pixelSize: metrics.captionSize
                            }
                            Label {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                text: parameter.modelData.value
                                color: metrics.text
                                font.pixelSize: metrics.captionSize
                                horizontalAlignment: Text.AlignRight
                                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                            }
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        visible: text.length > 0
                        text: page.profileValid && !page.serial.trim()
                              ? qsTr("请输入 DUT 序列号") : page.preview
                        color: page.profileValid && page.serial.trim() ? metrics.secondaryText : metrics.error
                        font.pixelSize: metrics.bodySize
                        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                    }
                }
            }
        }
        RowLayout {
            id: actionRow
            Layout.alignment: Qt.AlignRight
            IndustrialButton {
                text: "取消"
                icon.source: dismissIcon
                touchMode: page.touchMode
                Layout.minimumWidth: page.touchMode ? 108 : 92
                Layout.minimumHeight: metrics.controlHeight
                onClicked: page.cancelRequested()
            }
            IndustrialButton {
                touchMode: page.touchMode
                primary: true
                Layout.minimumWidth: page.touchMode ? 108 : 92
                text: "保存"
                icon.source: "../icons/check.svg"
                Layout.minimumHeight: metrics.controlHeight
                enabled: page.profileValid && page.serial.trim().length > 0
                onClicked: page.saveRequested()
            }
        }
    }
}
