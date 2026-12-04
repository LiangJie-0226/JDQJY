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
    readonly property bool splitPackets: tabs.currentIndex === 0 && width >= 1100
    readonly property string frameText: selectedFrame
        ? [selectedFrame.timestamp, selectedFrame.direction, selectedFrame.station].filter(Boolean).join(" · ")
          + "
" + selectedFrame.details + "

HEX
" + selectedFrame.hex
        : ""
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

    ActionDialog {
        id: packetDetails
        objectName: "packetDetailsDialog"
        touchMode: page.touchMode
        anchors.centerIn: parent
        width: Math.min(720, page.width - 24)
        height: Math.min(480, page.height - 24)
        modal: true
        title: "报文详情（只读）"
        confirmText: "关闭"
        cancelText: ""
        contentItem: ScrollView {
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            IndustrialTextArea {
                objectName: "packetDialogText"
                touchMode: page.touchMode
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.WrapAnywhere
                text: page.frameText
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
    IndustrialSurface {
        id: logFrame
        anchors.fill: parent
        anchors.margins: metrics.gap
        touchMode: page.touchMode
    }

    ColumnLayout {
        anchors.fill: logFrame
        anchors.margins: metrics.gap
        anchors.bottomMargin: metrics.gap + Math.max(0, keyboard.inset - metrics.gap)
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
            spacing: metrics.controlSpacing
            onCurrentIndexChanged: Qt.callLater(page.followLatest)
            IndustrialTab { touchMode: page.touchMode; text: "协议报文"; width: Math.min(140, (tabs.availableWidth - tabs.spacing) / 2); icon.source: "../icons/tab-task.svg"; onClicked: tabs.setCurrentIndex(0) }
            IndustrialTab { touchMode: page.touchMode; text: "连接日志"; width: Math.min(140, (tabs.availableWidth - tabs.spacing) / 2); icon.source: "../icons/tab-report.svg"; onClicked: tabs.setCurrentIndex(1) }
        }
        IndustrialSurface {
            visible: !page.compactInput
            Layout.fillWidth: true
            Layout.fillHeight: true
            touchMode: page.touchMode
            inset: true
            RowLayout {
                anchors.fill: parent
                anchors.margins: metrics.gap
                spacing: metrics.gap
                StackLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumWidth: 0
                    currentIndex: tabs.currentIndex
                    ListView {
                        id: packets
                        objectName: "protocolPackets"
                        visible: !page.compactInput
                        clip: true
                        model: frames
                        Label {
                            visible: packets.count === 0
                            anchors.top: parent.top
                            anchors.topMargin: 2 * metrics.gap
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            color: metrics.secondaryText
                            text: "暂无协议报文。启动模拟试验即可产生报文。"
                            wrapMode: Text.Wrap
                        }
                        ScrollBar.vertical: ScrollBar {}
                        delegate: ItemDelegate {
                            id: frameRow
                            required property string summary
                            required property string details
                            required property string hex
                            required property string timestamp
                            required property string station
                            required property string direction
                            required property string directionCode
                            width: packets.width
                            padding: 5
                            highlighted: page.selectedFrame?.hex === hex
                                         && page.selectedFrame?.timestamp === timestamp
                                         && page.selectedFrame?.station === frameRow.station
                                         && page.selectedFrame?.directionCode === directionCode
                            Accessible.name: [timestamp, directionCode, frameRow.station, summary].join(" ")
                            background: Rectangle {
                                radius: 3
                                color: frameRow.highlighted || frameRow.hovered ? (metrics.dark ? "#203d5c" : "#edf3f8") : "transparent"
                                border.color: frameRow.activeFocus ? metrics.accent : "transparent"
                            }
                            contentItem: RowLayout {
                                spacing: metrics.gap
                                Label {
                                    Layout.preferredWidth: 124
                                    text: frameRow.timestamp
                                    color: metrics.secondaryText
                                    font.family: "Consolas"
                                    elide: Text.ElideRight
                                }
                                Label {
                                    Layout.preferredWidth: 42
                                    text: "[" + frameRow.directionCode + "]"
                                    color: frameRow.directionCode === "RX" ? metrics.success : metrics.accent
                                    font.family: "Consolas"
                                }
                                Label {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    text: frameRow.hex
                                    color: metrics.text
                                    font.family: "Consolas"
                                    wrapMode: Text.WrapAnywhere
                                }
                            }
                            onClicked: {
                                follow.checked = false
                                page.selectedFrame = {timestamp, direction, directionCode, station: frameRow.station, details, hex}
                                if (!page.splitPackets)
                                    packetDetails.open()
                            }
                        }
                    }
                    ListView {
                        id: events
                        clip: true
                        model: connections
                        Label {
                            visible: events.count === 0
                            anchors.top: parent.top
                            anchors.topMargin: 2 * metrics.gap
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            color: metrics.secondaryText
                            text: "暂无连接日志。"
                            wrapMode: Text.Wrap
                        }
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
                IndustrialPanel {
                    visible: page.splitPackets
                    touchMode: page.touchMode
                    Layout.preferredWidth: logFrame.width * 0.38
                    Layout.fillHeight: true
                    Label {
                        text: "报文详情"
                        color: metrics.text
                        font.bold: true
                    }
                    ScrollView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        contentWidth: availableWidth
                        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                        IndustrialTextArea {
                            objectName: "inlinePacketText"
                            touchMode: page.touchMode
                            readOnly: true
                            selectByMouse: true
                            wrapMode: TextEdit.WrapAnywhere
                            text: page.frameText
                            placeholderText: "选择报文查看详情"
                        }
                    }
                }
            }
        }
        GridLayout {
            id: controls
            Layout.fillWidth: true
            readonly property bool stacked: !page.compactInput && width < (page.touchMode ? 840 : 680)
            columns: stacked ? 1 : 2
            columnSpacing: metrics.gap
            rowSpacing: metrics.controlSpacing
            Item {
                id: composer
                visible: tabs.currentIndex === 0
                readonly property bool compact: width < station.implicitWidth + send.implicitWidth
                    + 2 * metrics.gap + metrics.controlHeight * 3
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredWidth: 480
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
                    readOnly: !page.operationsAllowed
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
            RowLayout {
                visible: !page.compactInput
                Layout.alignment: Qt.AlignRight | Qt.AlignBottom
                Layout.fillWidth: false
                spacing: metrics.controlSpacing
                IndustrialButton {
                    touchMode: page.touchMode
                    visible: !page.compactInput
                    text: "清空"
                    icon.source: "../icons/action-delete.svg"
                    enabled: page.operationsAllowed
                    onClicked: page.clearRequested()
                }
                IndustrialCheckBox {
                    id: follow
                    visible: !page.compactInput
                    objectName: "followProtocolLog"
                    touchMode: page.touchMode
                    checked: true
                    text: "跟随最新"
                    onToggled: Qt.callLater(page.followLatest)
                }
            }
        }
    }
}
