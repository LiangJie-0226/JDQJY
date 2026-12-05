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
        width: Math.min(820, Math.max(0, parent.width - 24))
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

    component StopCell: Label {
        id: cell
        property bool heading: false
        property bool lastColumn: false
        height: stopPopup.rowHeight
        leftPadding: metrics.gap
        rightPadding: metrics.gap
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        color: heading ? metrics.secondaryText : metrics.text
        font.bold: heading
        font.pixelSize: metrics.bodySize
        background: Rectangle {
            color: cell.heading ? metrics.card : metrics.surface
            Rectangle { width: 1; height: parent.height; color: metrics.border }
            Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: metrics.border; visible: cell.lastColumn }
            Rectangle { width: parent.width; height: 1; color: metrics.border; visible: cell.heading }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: metrics.border }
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
        readonly property var columnWidths: [0.14, 0.17, 0.45, 0.24]
        readonly property int rowHeight: page.touchMode ? 52 : 44
        width: Math.min(720, Math.max(0, parent.width - 24))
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
                Layout.preferredHeight: (page.stopDialogRows.length + 1) * stopPopup.rowHeight
                clip: true
                model: page.stopDialogRows
                ScrollBar.vertical: ScrollBar {}
                header: Row {
                    width: stopList.width
                    Repeater {
                        model: ["选择", "工位", "DUT 序列号", "已完成轮次"]
                        delegate: StopCell {
                            required property int index
                            required property string modelData
                            width: stopList.width * stopPopup.columnWidths[index]
                            text: modelData
                            heading: true
                            lastColumn: index === 3
                        }
                    }
                }
                delegate: Row {
                    id: stationRow
                    required property var modelData
                    width: stopList.width
                    StopCell {
                        width: stationRow.width * stopPopup.columnWidths[0]
                        IndustrialCheckBox {
                            objectName: "stopTestCheck"
                            x: metrics.gap
                            anchors.verticalCenter: parent.verticalCenter
                            touchMode: page.touchMode
                            Accessible.name: "选择工位 " + (stationRow.modelData.slot + 1)
                            checked: page.stopSelectedSlots.includes(stationRow.modelData.slot)
                            onToggled: page.toggleStopSlot(stationRow.modelData.slot, checked)
                        }
                    }
                    Repeater {
                        model: [
                            "工位 " + String(stationRow.modelData.slot + 1).padStart(2, "0"),
                            stationRow.modelData.serial || "—",
                            stationRow.modelData.completed + " / " + stationRow.modelData.planned
                        ]
                        delegate: StopCell {
                            required property int index
                            required property string modelData
                            width: stationRow.width * stopPopup.columnWidths[index + 1]
                            text: modelData
                            lastColumn: index === 2
                        }
                    }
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
