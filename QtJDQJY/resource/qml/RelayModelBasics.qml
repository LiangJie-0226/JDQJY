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
    property int initialContacts: 4
    readonly property int contacts: contactField.currentIndex + 1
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
                model: {
                    const voltages = ["DC24V", "DC48V", "DC110V", "DC220V", "AC24V", "AC110V", "AC220V"]
                    if (page.initialVoltageType && !voltages.includes(page.initialVoltageType))
                        voltages.push(page.initialVoltageType)
                    return voltages
                }
                currentIndex: Math.max(0, find(page.initialVoltageType))
            }
        }
        FieldGroup {
            Caption { text: "触点对数" }
            IndustrialComboBox {
                id: contactField
                enabled: !page.readOnly
                touchMode: page.touchMode
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredHeight: metrics.controlHeight
                Accessible.name: "触点对数"
                model: Array.from({ length: 8 }, (_, index) => qsTr("%1 对").arg(index + 1))
                currentIndex: page.initialContacts - 1
            }
        }
        FieldGroup {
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
