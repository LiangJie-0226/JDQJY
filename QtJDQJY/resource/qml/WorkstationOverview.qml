// 作者 Liangjie，2026-11-26。总览展示独立工位状态，点击后由工作台处理目标工位。
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "common"

ScrollView {
    id: overview
    property bool operationsAllowed: true
    property bool touchMode: false
    property bool singleMode: false
    readonly property bool compact: availableWidth >= 900 && availableHeight < 620
    readonly property bool tightCards: compact && availableHeight < 500
    readonly property int cardInset: tightCards ? 4 : compact ? 8 : metrics.gap
    // Preserve the four-column grid on the 1024 × 600 operator panel.
    readonly property int columnCount: singleMode ? 1 : tightCards ? 4
        : availableWidth > 1100 ? 4 : availableWidth > 880 ? 3 : availableWidth > 620 ? 2 : 1
    ListModel { id: stationRows }
    function syncStations(stations) {
        for (let i = 0; i < stations.length; ++i) {
            if (i < stationRows.count)
                stationRows.set(i, stations[i])
            else
                stationRows.append(stations[i])
        }
        if (stationRows.count > stations.length)
            stationRows.remove(stations.length, stationRows.count - stations.length)
    }
    function updateStationProgress(slot, rounds, progress, status) {
        const row = singleMode ? 0 : slot
        if (row >= stationRows.count || stationRows.get(row).slotIndex !== slot)
            return
        stationRows.set(row, {completedRounds: rounds, progress: progress, status: status})
    }
    signal configurationRequested(int slot)
    signal detailsRequested(int slot)
    UiMetrics { id: metrics; touch: overview.touchMode && !overview.compact }
    contentWidth: availableWidth
    contentHeight: grid.height
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

    component ContactDiagram: Canvas {
        id: contactDiagram
        required property bool online
        property bool compactDiagram: false
        property string groupLabel: ""
        onGroupLabelChanged: requestPaint()
        readonly property color inactiveColor: metrics.dark ? "#778494" : "#697586"
        Layout.fillWidth: true
        Layout.preferredHeight: compactDiagram ? (overview.tightCards ? 21 : 32) : 76
        Layout.fillHeight: !compactDiagram
        Accessible.name: online ? "非实时释放位置示意，COM 与 NC 相连，NO 断开"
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
            const left = width * (groupLabel.length ? 0.40 : 0.31)
            const right = width * 0.70
            const ncY = height * 0.23
            const comY = height * 0.50
            const noY = height * 0.73
            ctx.lineWidth = compactDiagram ? 1 : 2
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
            ctx.font = compactDiagram ? "10px sans-serif" : "12px sans-serif"
            ctx.fillStyle = online ? metrics.text : inactiveColor
            if (groupLabel.length) ctx.fillText(groupLabel, 1, 8)
            ctx.fillText("COM", groupLabel.length ? 17 : Math.max(0, left - 39), comY + 4)
            ctx.fillText("NC", right + (compactDiagram ? 5 : 8), ncY + 3)
            ctx.fillText("NO", right + 8, noY + 3)
        }
    }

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
                readonly property bool showProgress: connected && hasTask && plannedRounds > 0
                readonly property bool hasResult: hasTask && status.startsWith("完成·")
                readonly property int exceededCount: exceededMetrics.length ? exceededMetrics.split("\n").length : 0
                readonly property bool sideBySide: overview.singleMode && width >= (overview.touchMode ? 760 : 680)
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 1
                implicitHeight: Math.max(body.implicitHeight, body.Layout.minimumHeight) + 2 * overview.cardInset
                radius: 8
                color: metrics.card
                border.color: card.selected && card.connected ? metrics.accent : metrics.border
                // 离线卡片整体变暗，一眼区分“离线”和“在线未配置”。
                opacity: card.connected ? 1 : 0.62

                ColumnLayout {
                    id: body
                    anchors.fill: parent
                    anchors.margins: overview.cardInset
                    spacing: overview.tightCards ? 0 : 5

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.minimumHeight: overview.tightCards ? 24 : metrics.controlHeight
                        spacing: metrics.gap
                        Label {
                            Layout.fillWidth: true
                            text: "工位 " + String(card.slotIndex + 1).padStart(2, "0")
                            color: metrics.text
                            font.pixelSize: metrics.titleSize + (overview.singleMode ? 6 : 3)
                            font.bold: true
                            elide: Text.ElideRight
                        }
                        StationBadge {
                            touchMode: overview.touchMode && !overview.compact
                            stateKey: card.stateKey || (card.running ? "running" : card.connected ? "online" : "offline")
                            captionOverride: overview.singleMode || !card.connected ? ""
                                             : card.status.startsWith("已停止·") ? "已停止"
                                             : card.running ? "执行中"
                                             : stateKey === "pending" ? "准备中"
                                             : card.hasResult ? "已完成"
                                             : (stateKey === "ready" && card.recognized && card.serial.length > 0)
                                               ? "待启动" : ""
                        }
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: 1
                        color: metrics.border
                    }
                    Label {
                        visible: !overview.singleMode && card.connected
                        Layout.fillWidth: true
                        text: card.modelName ? "型号  " + card.modelName : "未配置"
                        color: card.modelName ? metrics.text : metrics.secondaryText
                        font.pixelSize: metrics.bodySize
                        elide: Text.ElideRight
                    }
                    Label {
                        visible: !overview.singleMode && card.connected && card.serial.length > 0
                        Layout.fillWidth: true
                        text: "SN  " + card.serial
                        color: metrics.secondaryText
                        font.pixelSize: metrics.captionSize
                        elide: Text.ElideRight
                    }
                    GridLayout {
                        visible: overview.singleMode
                        Layout.fillWidth: true
                        Layout.fillHeight: true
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
                                    text: !card.recognized ? "等待板卡接入" : card.running ? "执行中" : card.status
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
                                        text: card.connected && card.contacts > 0 ? "非实时接线示意" : "未连接"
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
                                        model: overview.singleMode ? card.sketchContacts : 0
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
                                                ContactDiagram {
                                                    online: card.connected && card.contacts > 0
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                    Label {
                        visible: !overview.singleMode && !overview.compact && card.connected && card.contacts > 0
                                 && !card.showProgress
                        // 已载入配置时用测试模式和参数替代触点组一览，不增加卡片高度。
                        readonly property bool showsProfile: !overview.compact && card.modeText.length > 0
                        Layout.fillWidth: true
                        text: showsProfile
                              ? card.modeText + (card.parameters.length ? " · " + card.parameters : "")
                              : "触点组  " + Array.from({length: card.contacts}, (_, i) => "G" + (i + 1)).join("  ")
                        elide: Text.ElideRight
                        color: metrics.secondaryText
                        font.pixelSize: metrics.captionSize
                        ToolTip.visible: truncated && profileHover.hovered
                        ToolTip.text: text
                        HoverHandler { id: profileHover }
                    }
                    RowLayout {
                        visible: !overview.singleMode && card.showProgress
                        Layout.fillWidth: true
                        Label {
                            Layout.fillWidth: true
                            text: "轮次  " + card.completedRounds + " / " + card.plannedRounds
                            color: metrics.text
                        }
                        Label {
                            text: Math.floor(card.progress / 10) + "%"
                            color: metrics.accent
                        }
                    }
                    RoundBar {
                        visible: !overview.singleMode && card.showProgress
                        value: card.progress
                    }
                    Label {
                        visible: !overview.singleMode && card.connected && card.exceededCount > 0
                        Layout.fillWidth: true
                        // 直接列出超限指标名称，不必打开详情就能定位；放不下时悬停看全文。
                        text: "超限  " + card.exceededMetrics.split("\n").join("、")
                        color: metrics.error
                        font.bold: true
                        elide: Text.ElideRight
                        ToolTip.visible: truncated && exceededHover.hovered
                        ToolTip.text: card.exceededMetrics.split("\n").join("\n")
                        HoverHandler { id: exceededHover }
                    }
                    ColumnLayout {
                        visible: !overview.singleMode
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumHeight: overview.compact ? 0 : implicitHeight
                        spacing: overview.compact ? 0 : metrics.gap
                        Item { Layout.fillHeight: true }
                        GridLayout {
                            visible: card.connected && card.contacts > 0
                            Layout.fillWidth: true
                            columns: 2
                            uniformCellWidths: true
                            columnSpacing: 4
                            rowSpacing: overview.tightCards ? 2 : 7
                            Accessible.name: "继电器释放位置示意，非实时"
                            Repeater {
                                model: card.connected && !overview.singleMode ? card.contacts : 0
                                delegate: ColumnLayout {
                                    id: compactContact
                                    required property int index
                                    Layout.fillWidth: true
                                    spacing: 0
                                    Label {
                                        visible: !overview.compact
                                        text: "G" + (compactContact.index + 1)
                                        color: metrics.secondaryText
                                        font.pixelSize: metrics.captionSize
                                    }
                                    ContactDiagram {
                                        online: true
                                        compactDiagram: true
                                        groupLabel: overview.compact ? "G" + (compactContact.index + 1) : ""
                                    }
                                }
                            }
                        }
                        Image {
                            visible: !card.connected
                            Layout.alignment: Qt.AlignHCenter
                            Layout.preferredWidth: overview.tightCards ? 22 : 30
                            Layout.preferredHeight: Layout.preferredWidth
                            sourceSize: Qt.size(48, 48)
                            fillMode: Image.PreserveAspectFit
                            source: "data:image/svg+xml," + encodeURIComponent(
                                '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24">'
                                + '<path d="M7 3v4m6-4v4M5 7h10v3a5 5 0 0 1-5 5v4m5-1 5-5m-4 8 6-6"'
                                + ' fill="none" stroke="' + metrics.secondaryText
                                + '" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round"/></svg>')
                        }
                        Label {
                            visible: !card.connected
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            text: "未连接被测继电器"
                            color: metrics.text
                            font.pixelSize: metrics.bodySize
                        }
                        Label {
                            visible: !card.connected
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            text: "接入设备后可配置"
                            color: metrics.secondaryText
                            font.pixelSize: metrics.captionSize
                        }
                        Item { Layout.fillHeight: true }
                    }
                    RowLayout {
                        id: actions
                        uniformCellSizes: !overview.singleMode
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
                            enabled: overview.operationsAllowed && card.canConfigure
                            Layout.fillWidth: !overview.singleMode || !card.sideBySide
                            Layout.minimumHeight: overview.compact && overview.touchMode ? 44 : metrics.controlHeight
                            Layout.preferredHeight: overview.compact && overview.touchMode ? 44 : metrics.controlHeight
                            Layout.maximumHeight: overview.compact ? 44 : Infinity
                            onClicked: overview.configurationRequested(card.slotIndex)
                        }
                        IndustrialButton {
                            touchMode: overview.touchMode
                            text: "测量"
                            icon.source: "../icons/action-view.svg"
                            display: actions.iconOnly ? AbstractButton.IconOnly : AbstractButton.TextBesideIcon
                            Accessible.name: text
                            ToolTip.visible: actions.iconOnly && hovered
                            ToolTip.text: text
                            enabled: card.recognized && card.hasTask
                            Layout.fillWidth: !overview.singleMode || !card.sideBySide
                            Layout.minimumHeight: overview.compact && overview.touchMode ? 44 : metrics.controlHeight
                            Layout.preferredHeight: overview.compact && overview.touchMode ? 44 : metrics.controlHeight
                            Layout.maximumHeight: overview.compact ? 44 : Infinity
                            onClicked: overview.detailsRequested(card.slotIndex)
                        }
                    }
                }
            }
        }
    }
}
