// 作者 Liangjie，2026-11-26。总览展示独立工位状态，点击后由工作台处理目标工位。
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "common"

ScrollView {
    id: overview
    property bool touchMode: false
    property bool singleMode: false
    property var stations: []
    readonly property int columnCount: singleMode ? 1 : Math.max(1, Math.min(4,
        Math.floor((availableWidth + metrics.gap) / ((touchMode ? 264 : 232) + metrics.gap))))
    ListModel { id: stationRows }
    onStationsChanged: {
        for (let i = 0; i < stations.length; ++i) {
            if (i < stationRows.count)
                stationRows.set(i, stations[i])
            else
                stationRows.append(stations[i])
        }
        if (stationRows.count > stations.length)
            stationRows.remove(stations.length, stationRows.count - stations.length)
    }
    signal configurationRequested(int slot)
    signal detailsRequested(int slot)
    UiMetrics { id: metrics; touch: overview.touchMode }
    contentWidth: availableWidth
    contentHeight: grid.height
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

    component RoundBar: ProgressBar {
        id: bar
        Layout.fillWidth: true
        Layout.preferredHeight: overview.touchMode ? 8 : 6
        from: 0
        to: 1000
        padding: 0
        Accessible.name: "轮次进度"
        background: Rectangle {
            radius: height / 2
            color: metrics.canvas
            border.color: metrics.border
        }
        contentItem: Item {
            Rectangle {
                anchors.left: bar.mirrored ? undefined : parent.left
                anchors.right: bar.mirrored ? parent.right : undefined
                width: parent.width * bar.position
                height: parent.height
                radius: height / 2
                color: metrics.accent
            }
        }
    }

    GridLayout {
        id: grid
        width: overview.availableWidth
        // 等本轮布局计算完卡片的隐式尺寸，再分配剩余高度。
        Binding on height {
            value: Math.max(grid.implicitHeight, overview.availableHeight)
            delayed: true
        }
        columns: overview.columnCount
        uniformCellHeights: columns === 4
        columnSpacing: metrics.gap
        rowSpacing: metrics.gap

        Repeater {
            model: stationRows
            delegate: Rectangle {
                id: card
                required property int slotIndex
                required property bool selected
                required property string stateKey
                required property bool connected
                required property bool recognized
                required property string modelName
                required property string serial
                required property string status
                required property string exceededMetrics
                required property int contacts
                required property string modeText
                required property string parameters
                required property int progress
                required property int completedRounds
                required property int plannedRounds
                required property bool hasTask
                required property bool running
                required property bool canConfigure
                readonly property int sketchContacts: contacts > 0 ? contacts : 4
                readonly property bool sideBySide: overview.singleMode && width >= (overview.touchMode ? 760 : 680)
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 1
                implicitHeight: body.implicitHeight + 2 * metrics.gap
                radius: 8
                color: metrics.card
                border.color: card.selected ? metrics.accent : metrics.border

                ColumnLayout {
                    id: body
                    anchors.fill: parent
                    anchors.margins: metrics.gap
                    spacing: 6

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.minimumHeight: metrics.controlHeight
                        spacing: metrics.gap
                        Label {
                            text: (overview.singleMode ? "工位 " : "") + String(card.slotIndex + 1).padStart(2, "0")
                            color: metrics.text
                            font.pixelSize: metrics.titleSize + (overview.singleMode ? 6 : 3)
                            font.bold: true
                            elide: Text.ElideRight
                        }
                        StationBadge {
                            touchMode: overview.touchMode
                            stateKey: card.stateKey || (card.running ? "running" : card.connected ? "online" : "offline")
                        }
                        Item { Layout.fillWidth: true }
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: 1
                        color: metrics.border
                    }
                    Label {
                        visible: !overview.singleMode
                        Layout.fillWidth: true
                        text: !card.connected ? "未连接被测继电器"
                               : card.modelName ? "型号  " + card.modelName : "未配置"
                        color: card.modelName ? metrics.text : metrics.secondaryText
                        font.pixelSize: metrics.bodySize
                        elide: Text.ElideRight
                    }
                    Label {
                        visible: !overview.singleMode
                        Layout.fillWidth: true
                        text: !card.connected ? "请接入设备后配置"
                               : card.serial ? "DUT SN  " + card.serial : ""
                        color: metrics.secondaryText
                        font.pixelSize: metrics.captionSize
                        elide: Text.ElideRight
                    }
                    GridLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: overview.singleMode
                        columns: card.sideBySide ? 2 : 1
                        columnSpacing: metrics.gap
                        rowSpacing: metrics.gap

                        ColumnLayout {
                            visible: overview.singleMode
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.preferredWidth: 40
                            Layout.minimumWidth: 0
                            spacing: metrics.gap

                            IndustrialPanel {
                                touchMode: overview.touchMode
                                Layout.fillWidth: true
                                Layout.fillHeight: card.sideBySide
                                Label {
                                    Layout.fillWidth: true
                                    text: card.modelName || "未配置"
                                    color: metrics.text
                                    font.pixelSize: metrics.titleSize + 3
                                    font.bold: true
                                    wrapMode: Text.WrapAnywhere
                                }
                                Label {
                                    visible: text.length > 0
                                    Layout.fillWidth: true
                                    text: card.modeText ? card.modeText + " · " + card.parameters : ""
                                    color: metrics.secondaryText
                                    font.pixelSize: metrics.bodySize
                                    wrapMode: Text.Wrap
                                }
                                Label {
                                    visible: card.serial.length > 0
                                    Layout.fillWidth: true
                                    text: "DUT SN  " + card.serial
                                    color: metrics.secondaryText
                                    font.pixelSize: metrics.captionSize
                                    wrapMode: Text.WrapAnywhere
                                }
                            }
                            IndustrialPanel {
                                visible: card.plannedRounds > 0
                                touchMode: overview.touchMode
                                Layout.fillWidth: true
                                Layout.fillHeight: card.sideBySide
                                RowLayout {
                                    Layout.fillWidth: true
                                    Label {
                                        Layout.fillWidth: true
                                        text: "轮次进度"
                                        color: metrics.text
                                        font.bold: true
                                    }
                                    Label {
                                        text: card.completedRounds + " / " + card.plannedRounds
                                        color: metrics.text
                                    }
                                    Label {
                                        text: (card.hasTask ? Math.floor(card.progress / 10) : 0) + "%"
                                        color: metrics.accent
                                        font.bold: true
                                    }
                                }
                                RoundBar { value: card.hasTask ? card.progress : 0 }
                            }
                            IndustrialPanel {
                                touchMode: overview.touchMode
                                Layout.fillWidth: true
                                Layout.fillHeight: card.sideBySide
                                background: Rectangle {
                                    radius: 8
                                    color: metrics.card
                                    border.color: card.exceededMetrics.length > 0 ? metrics.error : metrics.border
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: card.recognized ? card.status : "等待板卡接入"
                                    color: card.exceededMetrics.length > 0 ? metrics.error : metrics.text
                                    font.bold: true
                                    wrapMode: Text.Wrap
                                }
                                Label {
                                    visible: text.length > 0
                                    Layout.fillWidth: true
                                    text: card.exceededMetrics
                                    color: metrics.text
                                    wrapMode: Text.Wrap
                                }
                            }
                        }

                        Frame {
                            Layout.fillWidth: true
                            Layout.fillHeight: overview.singleMode
                            Layout.preferredWidth: 60
                            Layout.minimumWidth: 0
                            padding: overview.singleMode ? metrics.gap : 0
                            background: IndustrialSurface { visible: overview.singleMode; touchMode: overview.touchMode }
                            contentItem: ColumnLayout {
                                RowLayout {
                                    visible: overview.singleMode
                                    Layout.fillWidth: true
                                    Label {
                                        Layout.fillWidth: true
                                        text: "继电器示意图"
                                        color: metrics.text
                                        font.pixelSize: metrics.titleSize
                                        font.bold: true
                                    }
                                    Label {
                                        text: card.connected && card.contacts > 0 ? "释放位置" : "未连接"
                                        color: metrics.secondaryText
                                    }
                                }
                                GridLayout {
                                    id: contactsGrid
                                    Layout.fillWidth: true
                                    Layout.fillHeight: overview.singleMode
                                    uniformCellWidths: true
                                    uniformCellHeights: true
                                    columnSpacing: metrics.gap
                                    rowSpacing: metrics.gap
                                    columns: card.sketchContacts > 1 && width >= (overview.singleMode ? 208 : 150) ? 2 : 1
                                    Repeater {
                                        model: card.sketchContacts
                                        Frame {
                                            id: contact
                                            required property int index
                                            Layout.fillWidth: true
                                            Layout.row: Math.floor(index / contactsGrid.columns)
                                            Layout.column: index % contactsGrid.columns
                                            Layout.fillHeight: overview.singleMode
                                            padding: overview.singleMode ? metrics.gap : 0
                                            background: Rectangle {
                                                visible: overview.singleMode
                                                radius: 6
                                                color: metrics.canvas
                                                border.color: metrics.border
                                            }
                                            contentItem: ColumnLayout {
                                                spacing: overview.singleMode ? 5 : 0
                                                Label {
                                                    text: "G" + (contact.index + 1)
                                                    color: metrics.text
                                                    font.pixelSize: metrics.captionSize
                                                    Layout.alignment: overview.singleMode ? Qt.AlignLeft : Qt.AlignHCenter
                                                }
                                                Canvas {
                                                    id: contactDiagram
                                                    readonly property bool online: card.connected && card.contacts > 0
                                                    readonly property color inactiveColor: metrics.dark ? "#778494" : "#697586"
                                                    Layout.fillWidth: true
                                                    Layout.preferredHeight: overview.singleMode ? 76 : 36
                                                    Layout.fillHeight: overview.singleMode
                                                    Accessible.name: online ? "释放位置示意，COM 与 NC 相连，NO 断开"
                                                                            : "未连接，灰色触点示意"
                                                    onWidthChanged: requestPaint()
                                                    onHeightChanged: requestPaint()
                                                    onOnlineChanged: requestPaint()
                                                    Connections {
                                                        target: metrics
                                                        function onDarkChanged() { contactDiagram.requestPaint() }
                                                    }
                                                    onPaint: {
                                                        const ctx = getContext("2d")
                                                        ctx.clearRect(0, 0, width, height)
                                                        const left = width * 0.31
                                                        const right = width * 0.70
                                                        const ncY = height * 0.23
                                                        const comY = height * 0.50
                                                        const noY = height * 0.73
                                                        ctx.lineWidth = 2
                                                        ctx.strokeStyle = online ? metrics.success : inactiveColor
                                                        ctx.beginPath()
                                                        ctx.moveTo(left, comY)
                                                        ctx.lineTo(online ? right : right - 11, online ? ncY : comY - 4)
                                                        ctx.stroke()
                                                        ctx.fillStyle = online ? metrics.success : inactiveColor
                                                        ctx.fillRect(right - 3, ncY - 3, 6, 6)
                                                        ctx.fillStyle = online ? metrics.text : inactiveColor
                                                        ctx.fillRect(left - 3, comY - 3, 6, 6)
                                                        ctx.fillStyle = online ? metrics.accent : inactiveColor
                                                        ctx.fillRect(right - 3, noY - 3, 6, 6)
                                                        ctx.font = "12px sans-serif"
                                                        ctx.fillStyle = online ? metrics.text : inactiveColor
                                                        ctx.fillText("COM", Math.max(0, left - 39), comY + 4)
                                                        ctx.fillText("NC", right + 8, ncY + 3)
                                                        ctx.fillText("NO", right + 8, noY + 3)
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                    RoundBar {
                        visible: !overview.singleMode && card.running
                        value: card.progress
                    }
                    Item {
                        visible: !overview.singleMode
                        Layout.fillHeight: true
                        Layout.preferredHeight: 0
                    }
                    RowLayout {
                        id: actions
                        Layout.fillWidth: !overview.singleMode || !card.sideBySide
                        Layout.alignment: Qt.AlignRight
                        readonly property bool iconOnly: !card.sideBySide && width < (overview.touchMode ? 204 : 166)
                        IndustrialButton {
                            touchMode: overview.touchMode
                            text: "配置"
                            icon.source: "../icons/nav-config.svg"
                            display: actions.iconOnly ? AbstractButton.IconOnly : AbstractButton.TextBesideIcon
                            Accessible.name: text
                            ToolTip.visible: actions.iconOnly && hovered
                            ToolTip.text: text
                            enabled: card.canConfigure
                            Layout.fillWidth: !overview.singleMode || !card.sideBySide
                            Layout.minimumHeight: metrics.controlHeight
                            onClicked: overview.configurationRequested(card.slotIndex)
                        }
                        IndustrialButton {
                            touchMode: overview.touchMode
                            text: overview.singleMode ? "测量详情" : "测量"
                            icon.source: "../icons/action-view.svg"
                            display: actions.iconOnly ? AbstractButton.IconOnly : AbstractButton.TextBesideIcon
                            Accessible.name: text
                            ToolTip.visible: actions.iconOnly && hovered
                            ToolTip.text: text
                            enabled: card.recognized && card.hasTask
                            Layout.fillWidth: !overview.singleMode || !card.sideBySide
                            Layout.minimumHeight: metrics.controlHeight
                            onClicked: overview.detailsRequested(card.slotIndex)
                        }
                    }
                }
            }
        }
    }
}
