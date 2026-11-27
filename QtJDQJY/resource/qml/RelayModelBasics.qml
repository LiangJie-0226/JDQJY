// 作者 Liangjie，2026-11-26。型号基本信息采用可滚动表单。
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "common"

ScrollView {
    id: page
    property bool touchMode: false
    property bool readOnly: false
    property alias code: codeField.text
    property alias modelName: nameField.text
    property string initialVoltageType: "DC24V"
    readonly property string voltageType: voltagePicker.currentText
    property alias contacts: contactField.value
    property real initialRatedVoltage: 24
    readonly property real ratedVoltage: Number.fromLocaleString(Qt.locale(), voltageField.text)
    property real initialRatedCurrent: 0
    readonly property real ratedCurrent: Number.fromLocaleString(Qt.locale(), currentField.text)
    property alias manufacturer: makerField.text
    property alias active: activeField.checked
    property alias notes: notesField.text
    signal notesCursorMoved()
    readonly property bool numericValid: voltageField.acceptableInput && currentField.acceptableInput
    UiMetrics { id: metrics; touch: page.touchMode }
    contentWidth: availableWidth
    clip: true
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

    component Caption: Label {
        color: metrics.text
        font.pixelSize: metrics.bodySize
    }
    component Field: IndustrialTextField {
        readOnly: page.readOnly
        touchMode: page.touchMode
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredHeight: metrics.controlHeight
    }

    component FieldGroup: ColumnLayout {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 1
        spacing: 4
    }

    GridLayout {
        id: form
        width: page.availableWidth
        columns: width >= 460 ? 2 : 1
        rowSpacing: metrics.gap
        columnSpacing: metrics.gap
        FieldGroup {
            Caption { text: "型号" }
            Field { id: codeField; Accessible.name: "型号编码" }
        }
        FieldGroup {
            Caption { text: "显示名称" }
            Field { id: nameField; Accessible.name: "显示名称" }
        }
        FieldGroup {
            Caption { text: "制造商" }
            Field { id: makerField; Accessible.name: "制造商" }
        }
        FieldGroup {
            Caption { text: "额定电压" }
            IndustrialComboBox {
                id: voltagePicker
                enabled: !page.readOnly
                touchMode: page.touchMode
                Layout.fillWidth: true
                Layout.preferredHeight: metrics.controlHeight
                model: ["DC24V", "DC48V", "DC110V", "DC220V", "AC24V", "AC110V", "AC220V"]
                currentIndex: Math.max(0, find(page.initialVoltageType))
                onActivated: voltageField.text = [24, 48, 110, 220, 24, 110, 220][currentIndex].toString()
            }
        }
        FieldGroup {
            Caption { text: "触点对数" }
            SpinBox {
                id: contactField
                enabled: !page.readOnly
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                textFromValue: value => qsTr("%1 对").arg(value)
                from: 1
                to: 8
                Accessible.name: "触点对数"
                Layout.preferredHeight: metrics.controlHeight
                font.pixelSize: metrics.bodySize
                palette.base: metrics.canvas
                palette.button: metrics.surface
                palette.mid: metrics.border
                palette.text: metrics.text
                palette.buttonText: metrics.text
                palette.highlight: metrics.accent
                background: IndustrialSurface {
                    touchMode: page.touchMode
                    inset: true
                    highlighted: contactField.visualFocus
                    implicitWidth: metrics.controlHeight * 3
                    implicitHeight: metrics.controlHeight
                }
                down.indicator: StepButton { increase: false }
                up.indicator: StepButton { increase: true }

                component StepButton: IndustrialSurface {
                    id: indicator
                    required property bool increase
                    readonly property bool onRight: increase !== contactField.mirrored
                    touchMode: page.touchMode
                    implicitWidth: metrics.controlHeight
                    width: implicitWidth
                    height: contactField.height
                    x: onRight ? contactField.width - width : 0
                    opacity: enabled ? 1 : 0.6
                    highlighted: indicator.increase ? contactField.up.pressed : contactField.down.pressed
                    Label {
                        anchors.centerIn: parent
                        text: indicator.increase ? "+" : "−"
                        color: indicator.enabled ? metrics.text : metrics.secondaryText
                        font.pixelSize: metrics.titleSize
                    }
                }
            }
        }
        FieldGroup {
            visible: page.readOnly
            Caption { text: "触点类型" }
            Field { text: qsTr("转换触点（CO）"); Accessible.name: "触点类型" }
        }
        FieldGroup {
            visible: !page.readOnly
            Caption { text: "额定电压（V）" }
            Field {
                id: voltageField
                Accessible.name: "额定电压"
                text: page.initialRatedVoltage.toLocaleString(Qt.locale(), "f", 1)
                validator: DoubleValidator { bottom: 0; top: 1000; decimals: 1; notation: DoubleValidator.StandardNotation }
                inputMethodHints: Qt.ImhFormattedNumbersOnly
            }
        }
        FieldGroup {
            visible: !page.readOnly
            Caption { text: "额定电流（A）" }
            Field {
                id: currentField
                Accessible.name: "额定电流"
                text: page.initialRatedCurrent.toLocaleString(Qt.locale(), "f", 4)
                validator: DoubleValidator { bottom: 0; top: 100; decimals: 4; notation: DoubleValidator.StandardNotation }
                inputMethodHints: Qt.ImhFormattedNumbersOnly
            }
        }
        FieldGroup {
            visible: !page.readOnly
            Caption { text: "状态" }
            IndustrialCheckBox {
                id: activeField
                enabled: !page.readOnly
                touchMode: page.touchMode
                text: "启用"
                Layout.minimumHeight: metrics.controlHeight
            }
        }
        FieldGroup {
            Layout.columnSpan: form.columns
            Caption { text: "备注" }
            IndustrialTextArea {
                id: notesField
                readOnly: page.readOnly
                touchMode: page.touchMode
                Accessible.name: "备注"
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(90, contentHeight + topPadding + bottomPadding)
                onCursorRectangleChanged: if (activeFocus) page.notesCursorMoved()
            }
        }
    }
}
