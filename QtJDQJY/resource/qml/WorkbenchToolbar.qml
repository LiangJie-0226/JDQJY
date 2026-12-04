// 作者 Liangjie，2026-11-26。实验操作栏通过信号调用现有试验流程。
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "common"

Rectangle {
    id: toolbar
    property bool operationsAllowed: true
    property bool touchMode: false
    UiMetrics { id: metrics; touch: toolbar.touchMode }
    property string title: "实验工作台"
    property string subtitle: "8工位继电器校验任务总览"
    property string modeText: "切换单台"
    property string actionText: "开始试验"
    property bool canStart: false
    property bool singleMode: false
    property int currentSlot: 0
    property var availableSlots: []
    property var batchCases: []
    property int batchCaseId: -1
    property bool batchCaseLocked: false
    property var stationSummary: []
    readonly property string startHint: !operationsAllowed ? "登录后可操作" : canStart || !stationSummary.length ? ""
        : stationSummary.some(station => station.stateKey === "running") ? "试验进行中"
        : stationSummary.some(station => station.stateKey === "pending") ? "等待下位机确认"
        : !stationSummary.some(station => station.stateKey !== "offline") ? "当前无在线工位"
        : singleMode ? "当前工位未满足启动条件" : "暂无满足启动条件的工位"
    // 窄窗口单独放置案例和工位，停止按钮出现时不会与提示占用同一格。
    readonly property bool stacked: width < (singleMode ? (touchMode ? 990 : 820)
                                                      : (touchMode ? 795 : 680))
    /** 有工位正在运行时才显示停止入口；等待启动应答的阶段不能撤回。 */
    readonly property bool stopping: stationSummary.some(station => station.stateKey === "running")
    implicitHeight: 16 + metrics.controlHeight * (stacked ? 2 : 1) + (stacked ? metrics.gap : 0)
    signal modeRequested()
    signal startRequested()
    signal stopRequested()
    signal slotRequested(int slot)
    signal batchCaseRequested(int caseId)

    color: metrics.surface
    border.color: metrics.border
    radius: 8

    GridLayout {
        anchors.fill: parent
        anchors.margins: 8
        columns: 7
        columnSpacing: metrics.gap
        rowSpacing: toolbar.stacked ? metrics.gap : 0

        IndustrialButton {
            touchMode: toolbar.touchMode
            primary: true
            Layout.row: 0
            Layout.column: 1
            Layout.minimumWidth: toolbar.touchMode ? 142 : 120
            text: toolbar.startHint.length ? "开始试验" : toolbar.actionText.replace(/^▶\s*/, "")
            icon.source: "../icons/action-start.svg"
            enabled: toolbar.operationsAllowed && toolbar.canStart
            onClicked: toolbar.startRequested()
        }
        IndustrialButton {
            objectName: "stopTestButton"
            touchMode: toolbar.touchMode
            destructive: true
            visible: toolbar.stopping
            Layout.row: 0
            Layout.column: 2
            Layout.minimumWidth: toolbar.touchMode ? 142 : 120
            text: "停止试验"
            icon.source: "../icons/action-stop.svg"
            Accessible.name: text
            Accessible.description: "停止正在运行的试验，可按工位选择"
            enabled: toolbar.operationsAllowed
            onClicked: toolbar.stopRequested()
        }
        IndustrialComboBox {
            id: batchCasePicker
            objectName: "batchCasePicker"
            Layout.row: toolbar.stacked ? 1 : 0
            Layout.column: toolbar.stacked ? 0 : toolbar.stopping ? 3 : 2
            Layout.preferredWidth: toolbar.touchMode ? 220 : 190
            Layout.preferredHeight: metrics.controlHeight
            touchMode: toolbar.touchMode
            model: toolbar.batchCases
            textRole: "label"
            valueRole: "id"
            currentIndex: toolbar.batchCaseId > 0 ? indexOfValue(toolbar.batchCaseId) : -1
            displayText: currentIndex >= 0 ? currentText : "选择试验类型"
            enabled: toolbar.operationsAllowed && count > 0 && !toolbar.batchCaseLocked
            Accessible.name: "批次试验类型"
            onActivated: toolbar.batchCaseRequested(currentValue)
        }
        Rectangle {
            id: modes
            Layout.row: 0
            Layout.column: 0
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
            visible: toolbar.singleMode && !toolbar.stacked
            Layout.row: 0
            Layout.column: 4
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
            Layout.column: toolbar.stacked ? 1 : 5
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
        Label {
            Layout.row: toolbar.stacked ? 1 : 0
            Layout.column: toolbar.stacked ? (toolbar.singleMode ? 2 : 1)
                                           : toolbar.singleMode ? 6 : toolbar.stopping ? 4 : 3
            Layout.columnSpan: toolbar.stacked ? (toolbar.singleMode ? 5 : 6) : 1
            Layout.minimumWidth: 0
            Layout.fillWidth: true
            text: toolbar.startHint
            elide: Text.ElideRight
            color: metrics.secondaryText
            font.pixelSize: metrics.bodySize
            ToolTip.visible: truncated && hintHover.hovered
            ToolTip.text: text
            HoverHandler { id: hintHover }
        }
    }
}
