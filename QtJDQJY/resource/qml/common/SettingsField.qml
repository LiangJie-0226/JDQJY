// 作者 Liangjie，2026-11-26。元数据字段共用输入控件、单位提示和文件选择入口。
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ColumnLayout {
    id: field
    required property var definition
    property var currentValue
    property bool touchMode: false
    signal valueEdited(var value)
    signal browseRequested()
    signal editorFocused(Item editor)
    UiMetrics { id: metrics; touch: field.touchMode }
    spacing: 4
    GridLayout {
        id: editorRow
        Layout.fillWidth: true
        columns: width >= 330 ? 2 : 1
        columnSpacing: metrics.gap
        rowSpacing: 4
        Label {
            Layout.fillWidth: editorRow.columns === 1
            Layout.preferredWidth: editorRow.columns === 2 ? Math.min(170, editorRow.width * 0.4) : -1
            text: field.definition.label
            color: metrics.text
            font.pixelSize: metrics.bodySize
            wrapMode: Text.Wrap
        }
        Loader {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredWidth: 180
            sourceComponent: field.definition.type === "check" ? toggleEditor
                           : field.definition.type === "combo" ? optionEditor : inputEditor
        }
    }
    Component {
        id: toggleEditor
        IndustrialCheckBox {
            touchMode: field.touchMode
            text: "启用"
            Accessible.name: field.definition.label
            checked: Boolean(field.currentValue)
            onToggled: field.valueEdited(checked)
        }
    }
    Component {
        id: optionEditor
        IndustrialComboBox {
            touchMode: field.touchMode
            readonly property var displayNames: ({
                "system_config/language": {zh_CN: "简体中文", en_US: "英语"},
                "system_config/theme": {dark_industrial: "工业深蓝", light: "浅灰蓝"}
            })
            model: (field.definition.options ?? []).map(value => ({
                value: value,
                label: displayNames[field.definition.key]?.[value] ?? value
            }))
            textRole: "label"
            valueRole: "value"
            currentIndex: model.findIndex(option => option.value === String(field.currentValue))
            Accessible.name: field.definition.label
            onActivated: field.valueEdited(currentValue)
        }
    }
    Component {
        id: inputEditor
        GridLayout {
            columns: field.definition.type === "path" && width >= 230 ? 2 : 1
            columnSpacing: metrics.gap
            rowSpacing: 4
            IndustrialTextField {
                id: input
                touchMode: field.touchMode
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredHeight: metrics.controlHeight
                text: String(field.currentValue ?? "")
                selectByMouse: true
                Accessible.name: field.definition.label
                inputMethodHints: ["spin", "doublespin"].includes(field.definition.type)
                                  ? Qt.ImhFormattedNumbersOnly : Qt.ImhNone
                onTextEdited: field.valueEdited(text)
                onActiveFocusChanged: if (activeFocus) field.editorFocused(input)
            }
            IndustrialButton {
                visible: field.definition.type === "path"
                Layout.alignment: Qt.AlignRight
                Layout.minimumHeight: metrics.controlHeight
                touchMode: field.touchMode
                text: "浏览"
                icon.source: folderIcon
                onClicked: field.browseRequested()
            }
        }
    }
}
