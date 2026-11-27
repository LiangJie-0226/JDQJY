// 作者 Liangjie，2026-11-26。实验操作栏通过信号调用现有试验流程。
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "common"

Rectangle {
    id: toolbar
    property bool touchMode: false
    UiMetrics { id: metrics; touch: toolbar.touchMode }
    property string title: "实验工作台"
    property string subtitle: "8工位继电器校验任务总览"
    property string modeText: "切换单台"
    property string actionText: "▶ 开始试验"
    property bool canStart: false
    property bool singleMode: false
    property int currentSlot: 0
    property var availableSlots: []
    readonly property bool stacked: singleMode && width < (touchMode ? 520 : 450)
    implicitHeight: 16 + metrics.controlHeight * (stacked ? 2 : 1) + (stacked ? metrics.gap : 0)
    signal modeRequested()
    signal startRequested()
    signal slotRequested(int slot)

    color: metrics.surface
    border.color: metrics.border
    radius: 8

    GridLayout {
        anchors.fill: parent
        anchors.margins: 8
        columns: 5
        columnSpacing: metrics.gap
        rowSpacing: toolbar.stacked ? metrics.gap : 0

        IndustrialButton {
            touchMode: toolbar.touchMode
            primary: true
            Layout.row: 0
            Layout.column: 0
            Layout.minimumWidth: toolbar.touchMode ? 142 : 120
            text: toolbar.actionText
            enabled: toolbar.canStart
            onClicked: toolbar.startRequested()
        }
        Rectangle {
            id: modes
            Layout.row: 0
            Layout.column: 1
            Layout.preferredWidth: toolbar.touchMode ? 180 : 150
            Layout.preferredHeight: metrics.controlHeight
            color: metrics.canvas
            border.color: metrics.border
            radius: 6

            RowLayout {
                anchors.fill: parent
                anchors.margins: 2
                spacing: 2
                Repeater {
                    model: ["单台", "多工位"]
                    delegate: Button {
                        id: modeButton
                        required property int index
                        required property string modelData
                        readonly property bool selected: (index === 0) === toolbar.singleMode
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.preferredWidth: 1
                        text: modelData
                        Accessible.name: text
                        Accessible.selected: selected
                        font.pixelSize: metrics.bodySize
                        font.bold: selected
                        contentItem: Label {
                            text: modeButton.text
                            font: modeButton.font
                            color: modeButton.selected ? metrics.canvas : metrics.text
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                        background: Rectangle {
                            radius: 4
                            color: modeButton.selected ? metrics.accent
                                   : modeButton.hovered ? metrics.card : "transparent"
                            border.width: modeButton.visualFocus ? 1 : 0
                            border.color: modeButton.selected ? metrics.canvas : metrics.accent
                        }
                        onClicked: if (!selected) toolbar.modeRequested()
                    }
                }
            }
        }
        Label {
            visible: toolbar.singleMode
            Layout.row: toolbar.stacked ? 1 : 0
            Layout.column: toolbar.stacked ? 0 : 2
            text: "工位"
            color: metrics.secondaryText
            font.pixelSize: metrics.bodySize
        }
        IndustrialComboBox {
            id: slotPicker
            touchMode: toolbar.touchMode
            implicitWidth: 128
            visible: toolbar.singleMode
            Layout.row: toolbar.stacked ? 1 : 0
            Layout.column: toolbar.stacked ? 1 : 3
            enabled: count > 1
            Layout.preferredHeight: metrics.controlHeight
            model: toolbar.availableSlots
            valueRole: "slot"
            textRole: "label"
            currentIndex: count ? indexOfValue(toolbar.currentSlot) : -1
            displayText: currentIndex >= 0 ? currentText
                         : "工位 " + String(toolbar.currentSlot + 1).padStart(2, "0")
            Accessible.name: "选择工位"
            onActivated: toolbar.slotRequested(currentValue)
        }
        Item { Layout.row: 0; Layout.column: 4; Layout.fillWidth: true }
    }
}
