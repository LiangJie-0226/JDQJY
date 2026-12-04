// 作者 Liangjie，2026-11-26。工位列表独立滚动，试验操作栏固定在顶部。
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "common"

Rectangle {
    id: page
    property bool operationsAllowed: true
    property bool touchMode: false
    property bool configurationOpen: false
    property var stationSummary: []
    /** 停止试验确认框：rows 为运行中的工位，slots 为用户勾选的要停止的工位。 */
    property bool stopDialogOpen: false
    property var stopDialogRows: []
    property var stopSelectedSlots: []
    signal stopConfirmed(var slots)
    UiMetrics { id: metrics; touch: page.touchMode }
    color: metrics.surface

    function toggleStopSlot(slot, selected) {
        const slots = stopSelectedSlots.filter(value => value !== slot)
        if (selected)
            slots.push(slot)
        stopSelectedSlots = slots
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: metrics.gap
        spacing: metrics.gap
        WorkbenchToolbar {
            operationsAllowed: page.operationsAllowed
            objectName: "workbenchToolbar"
            Layout.fillWidth: true
            Layout.preferredHeight: implicitHeight
            touchMode: page.touchMode
            stationSummary: page.stationSummary
        }
        WorkstationOverview {
            operationsAllowed: page.operationsAllowed
            objectName: "workstationOverview"
            Layout.fillWidth: true
            Layout.fillHeight: true
            touchMode: page.touchMode
        }
    }

    Popup {
        id: configurationPopup
        parent: Overlay.overlay
        anchors.centerIn: parent
        visible: page.visible && page.configurationOpen
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        padding: 1
        width: Math.min(page.touchMode ? 800 : 720, Math.max(0, parent.width - 32))
        height: Math.min(configuration.implicitHeight + topPadding + bottomPadding,
                         Math.max(0, parent.height - 32))
        Overlay.modal: Rectangle { color: "#9908111f" }
        background: IndustrialSurface { touchMode: page.touchMode; color: metrics.surface }
        onClosed: {
            if (page.configurationOpen)
                configuration.cancelRequested()
        }
        contentItem: SlotConfiguration {
            id: configuration
            objectName: "slotConfiguration"
            touchMode: page.touchMode
        }
    }

    Popup {
        id: stopPopup
        objectName: "stopTestPopup"
        parent: Overlay.overlay
        anchors.centerIn: parent
        visible: page.visible && page.stopDialogOpen
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        padding: 2 * metrics.gap
        Overlay.modal: Rectangle { color: "#9908111f" }
        background: IndustrialSurface { touchMode: page.touchMode; color: metrics.surface }
        width: Math.min(560, Math.max(0, parent.width - 24))
        height: Math.min(stopContent.implicitHeight + topPadding + bottomPadding,
                         Math.max(0, parent.height - 24))
        onClosed: if (page.stopDialogOpen) page.stopDialogOpen = false

        contentItem: ColumnLayout {
            id: stopContent
            spacing: metrics.gap
            Label {
                Layout.fillWidth: true
                text: "停止试验"
                color: metrics.text
                font.pixelSize: metrics.titleSize
                font.bold: true
            }
            // 高度按行数计算：若绑定 contentHeight，初始高度为 0 时列表不会创建任何行。
            ListView {
                id: stopList
                objectName: "stopTestList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: metrics.controlHeight
                Layout.preferredHeight: page.stopDialogRows.length * (metrics.controlHeight + 4)
                clip: true
                spacing: 4
                model: page.stopDialogRows
                ScrollBar.vertical: ScrollBar {}
                delegate: IndustrialCheckBox {
                    required property var modelData
                    objectName: "stopTestCheck"
                    width: stopList.width
                    touchMode: page.touchMode
                    text: modelData.label
                    checked: page.stopSelectedSlots.indexOf(modelData.slot) >= 0
                    onToggled: page.toggleStopSlot(modelData.slot, checked)
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: metrics.gap
                Label {
                    Layout.fillWidth: true
                    text: "已选 " + page.stopSelectedSlots.length + " 个工位"
                    color: metrics.text
                    font.pixelSize: metrics.bodySize
                }
                IndustrialButton {
                    touchMode: page.touchMode
                    text: "取消"
                    icon.source: dismissIcon
                    onClicked: stopPopup.close()
                }
                IndustrialButton {
                    objectName: "confirmStopButton"
                    touchMode: page.touchMode
                    destructive: true
                    text: "停止所选工位"
                    icon.source: "../icons/action-stop.svg"
                    enabled: page.stopSelectedSlots.length > 0
                    onClicked: {
                        const slots = page.stopSelectedSlots.slice()
                        page.stopDialogOpen = false
                        page.stopConfirmed(slots)
                    }
                }
            }
        }
    }
}
