// 作者 Liangjie，2026-11-26。通信日志支持纵向浏览和触摸操作。
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "common"

Rectangle {
    id: page
    property bool operationsAllowed: true
    property bool touchMode: false
    property string heartbeatState: "lost"
    property string heartbeatText: "心跳未建立"
    property var selectedFrame: null
    // 键盘压缩可用高度时，优先保留发送区，收起只读内容。
    readonly property bool compactInput: visible && input.activeFocus && keyboard.inset > 0
        && height - keyboard.inset < metrics.navigationHeight + 4 * metrics.controlHeight + 5 * metrics.gap
    signal clearRequested()
    signal sendRequested(int slot, string text)
    UiMetrics { id: metrics; touch: page.touchMode }
    KeyboardAvoidance {
        id: keyboard
        target: page
        enabled: page.visible && input.activeFocus
    }
    color: metrics.surface

    ListModel { id: frames }
    ListModel { id: connections }
    function followLatest() {
        if (!follow.checked)
            return
        if (frames.count > 0) {
            const latest = frames.get(frames.count - 1)
            selectedFrame = {timestamp: latest.timestamp, direction: latest.direction,
                             directionCode: latest.directionCode, station: latest.station,
                             details: latest.details, hex: latest.hex}
        }
        if (tabs.currentIndex === 0)
            packets.positionViewAtEnd()
        else
            events.positionViewAtEnd()
    }
    function appendFrame(entry) {
        frames.append(entry)
        if (frames.count > 1000) frames.remove(0)
        if (follow.checked)
            Qt.callLater(page.followLatest)
    }
    function appendConnection(entry) {
        connections.append({message: entry})
        if (connections.count > 1000) connections.remove(0)
        if (follow.checked && tabs.currentIndex === 1)
            Qt.callLater(page.followLatest)
    }
    function clearLogs() {
        frames.clear()
        connections.clear()
        selectedFrame = null
    }

    component PacketColumns: GridLayout {
        id: packetColumns
        property var values: []
        property bool titleRow: false
        columns: 5
        columnSpacing: metrics.gap
        Repeater {
            model: packetColumns.values
            Label {
                required property int index
                required property string modelData
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredWidth: index === 0 || index === 4 ? 2 : 1
                text: modelData
                color: metrics.text
                font.pixelSize: metrics.bodySize
                font.bold: packetColumns.titleRow
                elide: Text.ElideRight
            }
        }
    }

    ActionDialog {
        id: help
        touchMode: page.touchMode
        anchors.centerIn: parent
        width: Math.min(520, page.width - 24)
        height: Math.min(330, page.height - 24)
        modal: true
        title: "BACP V1 协议说明"
        confirmText: "关闭"
        cancelText: ""
        contentItem: ScrollView {
            id: helpScroll
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            Label {
                width: helpScroll.availableWidth
                wrapMode: Text.WrapAnywhere
                text: "多字节字段为小端序。\nBA 同步字 | 版本 | 命令 | 从机 ID | 通道 | 标志 | 序号 | 参数 | 载荷长度 | 载荷 | CRC16/MODBUS\n标志 bit0：要求应答；bit1：当前为应答帧。"
            }
        }
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: metrics.gap
        anchors.bottomMargin: metrics.gap + keyboard.inset
        spacing: page.height < 560 ? 6 : metrics.gap
        clip: true
        RowLayout {
            visible: !page.compactInput
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                text: "心跳状态 · " + page.heartbeatText
                color: page.heartbeatState === "lost" ? metrics.secondaryText : metrics.success
                elide: Text.ElideRight
            }
            IndustrialButton {
                touchMode: page.touchMode
                text: "协议说明"
                icon.source: "../icons/nav-about.svg"
                onClicked: help.open()
            }
        }
        TabBar {
            background: Item {}
            id: tabs
            visible: !page.compactInput
            Layout.fillWidth: true
            Layout.preferredHeight: metrics.navigationHeight
            onCurrentIndexChanged: Qt.callLater(page.followLatest)
            IndustrialTab { touchMode: page.touchMode; text: "协议报文"; icon.source: "../icons/tab-task.svg"; onClicked: tabs.setCurrentIndex(0) }
            IndustrialTab { touchMode: page.touchMode; text: "连接日志"; icon.source: "../icons/tab-report.svg"; onClicked: tabs.setCurrentIndex(1) }
        }
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: tabs.currentIndex
            GridLayout {
                id: packetPane
                readonly property bool split: metrics.canSplit(width, height) && keyboard.inset === 0
                columns: split ? 2 : 1
                columnSpacing: metrics.gap
                rowSpacing: 4
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumWidth: 0
                    visible: !page.compactInput
                    Layout.preferredWidth: packetPane.split ? packetPane.width * 0.61 : -1
                    spacing: 4
                    IndustrialPanel {
                        verticalPadding: Math.max(2, metrics.gap / 2)
                        Layout.fillWidth: true
                        touchMode: page.touchMode
                        PacketColumns {
                            Layout.fillWidth: true
                            titleRow: true
                            values: ["时间", "方向", "工位", "报文长度", "报文摘要"]
                        }
                    }
                    ListView {
                        id: packets
                        objectName: "protocolPackets"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumHeight: metrics.controlHeight
                        Layout.preferredHeight: metrics.controlHeight * 3
                        Layout.verticalStretchFactor: 2
                        clip: true
                        model: frames
                        ScrollBar.vertical: ScrollBar {}
                        delegate: ItemDelegate {
                            id: frameRow
                            highlighted: page.selectedFrame?.hex === hex
                                         && page.selectedFrame?.timestamp === timestamp
                                         && page.selectedFrame?.station === frameRow.station
                                         && page.selectedFrame?.directionCode === directionCode
                            background: IndustrialSurface { touchMode: page.touchMode; highlighted: frameRow.highlighted }
                            required property string summary
                            required property string details
                            required property string hex
                            required property string timestamp
                            required property string station
                            required property string direction
                            required property string directionCode
                            required property int byteCount
                            width: packets.width
                            padding: metrics.gap
                            implicitHeight: metrics.controlHeight
                            Accessible.name: [timestamp, directionCode, frameRow.station, summary].join(" ")
                            contentItem: PacketColumns {
                                values: [frameRow.timestamp, frameRow.directionCode, frameRow.station,
                                         frameRow.byteCount + " 字节",
                                         [frameRow.summary, frameRow.hex].filter(Boolean).join(" · ")]
                            }
                            onClicked: {
                                follow.checked = false
                                page.selectedFrame = {timestamp, direction, directionCode,
                                                      station: frameRow.station, details, hex}
                            }
                        }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumHeight: metrics.controlHeight
                    Layout.preferredHeight: metrics.controlHeight * 2
                    Layout.minimumWidth: 0
                    Layout.preferredWidth: packetPane.split ? packetPane.width * 0.39 : -1
                    Layout.verticalStretchFactor: 1
                    IndustrialPanel {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumHeight: metrics.controlHeight
                        visible: !page.compactInput
                        Layout.maximumHeight: packetPane.split ? Infinity : 150
                        touchMode: page.touchMode
                        heading: height >= metrics.controlHeight * 1.5 ? "报文详情（只读）" : ""
                        iconName: "tab-report.svg"
                        ScrollView {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.minimumHeight: metrics.captionSize * 2
                            clip: true
                            contentWidth: availableWidth
                            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                            IndustrialTextArea {
                                objectName: "packetHexDetails"
                                touchMode: page.touchMode
                                readOnly: true
                                selectByMouse: true
                                wrapMode: TextEdit.WrapAnywhere
                                text: page.selectedFrame
                                      ? [page.selectedFrame.timestamp, page.selectedFrame.direction, page.selectedFrame.station]
                                        .filter(Boolean).join(" · ") + "\n" + page.selectedFrame.details
                                        + "\n\nHEX\n" + page.selectedFrame.hex
                                      : ""
                            }
                        }
                    }
                    Item {
                        id: composer
                        readonly property bool compact: width < station.implicitWidth + send.implicitWidth
                            + 2 * metrics.gap + metrics.controlHeight * 3
                        Layout.fillWidth: true
                        implicitHeight: metrics.controlHeight * (compact ? 2 : 1) + (compact ? metrics.gap : 0)
                        IndustrialComboBox {
                            id: station
                            touchMode: page.touchMode
                            anchors.left: parent.left
                            anchors.top: parent.top
                            width: Math.min(implicitWidth, composer.compact ? composer.width
                                           : Math.max(0, composer.width - send.width - metrics.gap))
                            model: ["工位 #1", "工位 #2", "工位 #3", "工位 #4", "工位 #5", "工位 #6", "工位 #7", "工位 #8"]
                            height: metrics.controlHeight
                        }
                        IndustrialTextField {
                            id: input
                            touchMode: page.touchMode
                            x: composer.compact ? 0 : station.width + metrics.gap
                            y: composer.compact ? metrics.controlHeight + metrics.gap : 0
                            width: Math.max(0, send.x - x - metrics.gap)
                            height: metrics.controlHeight
                            placeholderText: "输入 HEX"
                            Accessible.name: "HEX 输入"
                            onAccepted: if (send.enabled) send.clicked()
                        }
                        IndustrialButton {
                            id: send
                            touchMode: page.touchMode
                            primary: true
                            text: "发送"
                            icon.source: "../icons/home-arrow.svg"
                            anchors.right: parent.right
                            y: input.y
                            enabled: page.operationsAllowed && input.text.trim().length > 0
                            height: metrics.controlHeight
                            onClicked: page.sendRequested(station.currentIndex, input.text)
                        }
                    }
                }
            }
            ListView {
                id: events
                clip: true
                model: connections
                ScrollBar.vertical: ScrollBar {}
                delegate: Label {
                    required property string message
                    width: events.width
                    text: message
                    color: metrics.text
                    padding: 4
                    wrapMode: Text.WrapAnywhere
                }
            }
        }
        RowLayout {
            visible: !page.compactInput
            Layout.fillWidth: true
            IndustrialButton {
                touchMode: page.touchMode
                text: "清空"
                icon.source: "../icons/action-delete.svg"
                enabled: page.operationsAllowed
                onClicked: page.clearRequested()
            }
            IndustrialCheckBox {
                id: follow
                objectName: "followProtocolLog"
                touchMode: page.touchMode
                checked: true
                text: "跟随最新"
                onToggled: Qt.callLater(page.followLatest)
            }
        }
    }
}
