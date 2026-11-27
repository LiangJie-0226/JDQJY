/* 作者 Liangjie；创建日期：2026-10-29。串口固化与 TCP 验证分栏。 */
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
import "../components"

Rectangle {
    id: panel
    objectName: "boardIdentityPage"
    color: metrics.cardBg
    radius: metrics.radius
    border.color: metrics.border
    Theme { id: metrics }

    property var service: null
    property bool networkConfirming: false
    property var serialChoices: []
    property string tcpStartError: ""
    readonly property bool networkInputValid: mac.acceptableInput && ipv4.acceptableInput
                                              && mask.acceptableInput && gateway.acceptableInput
                                              && boardId.acceptableInput
    readonly property var peers: service ? service.peers : []
    readonly property var selectedPeer: service ? peers.find(peer => peer.id === service.selectedPeer) : null
    onVisibleChanged: if (!visible) networkConfirming = false
    onServiceChanged: serialChoices = service ? service.serialPorts : []

    function clearNetworkFields() {
        mac.clear()
        ipv4.clear()
        mask.clear()
        gateway.clear()
        boardId.clear()
    }

    Connections {
        target: panel.service
        ignoreUnknownSignals: true
        function onChanged() {
            if (!panel.service.serialOpen || panel.service.busy)
                panel.networkConfirming = false
            if (!panel.service.serialOpen)
                panel.clearNetworkFields()
        }
        function onIdentityRead() {
            if (!panel.service.serialOpen)
                return
            const value = panel.service.identity
            mac.text = (value.mac || "").toUpperCase()
            ipv4.text = value.ipv4 || ""
            mask.text = value.netmask || ""
            gateway.text = value.gateway || ""
            boardId.text = value.boardId === undefined ? "" : String(value.boardId)
        }
    }

    component PanelCard: Frame {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 1
        Layout.alignment: Qt.AlignTop
        padding: metrics.spaceL
        background: Rectangle {
            color: metrics.cardAlt
            radius: metrics.radius
            border.color: metrics.border
        }
    }
    component Heading: Label {
        Layout.fillWidth: true
        color: metrics.textMain
        font.pixelSize: metrics.fontTitle
        font.bold: true
    }
    component Description: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
        color: metrics.textSub
    }
    component Ipv4Field: TouchTextField {
        Layout.fillWidth: true
        validator: RegularExpressionValidator {
            regularExpression: /(?:(?:25[0-5]|2[0-4][0-9]|1[0-9]{2}|[1-9]?[0-9])\.){3}(?:25[0-5]|2[0-4][0-9]|1[0-9]{2}|[1-9]?[0-9])/
        }
    }

    ScrollView {
        id: scroll
        anchors.fill: parent
        anchors.margins: metrics.spaceL
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        clip: true

        GridLayout {
            width: scroll.availableWidth
            columns: width >= (metrics.touch ? 920 : 740) ? 2 : 1
            columnSpacing: metrics.spaceL
            rowSpacing: metrics.spaceL

            PanelCard {
                contentItem: ColumnLayout {
                    spacing: metrics.spaceM
                    Heading { text: qsTr("固化参数") }
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("接入一块板卡的 USB CDC，选择 COM 口。保存并回读后，手动重启板卡使配置生效。")
                        wrapMode: Text.Wrap
                        color: metrics.textMain
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        TouchComboBox {
                            id: serialPort
                            Layout.fillWidth: true
                            model: panel.serialChoices
                            enabled: panel.service && !panel.service.serialOpen
                            Component.onCompleted: if (panel.service) panel.serialChoices = panel.service.serialPorts
                        }
                        TouchButton {
                            text: qsTr("刷新")
                            enabled: panel.service && !panel.service.serialOpen
                            onClicked: panel.serialChoices = panel.service.serialPorts
                        }
                        TouchButton {
                            text: panel.service && panel.service.serialOpen ? qsTr("关闭串口") : qsTr("打开串口")
                            highlighted: true
                            enabled: panel.service && !panel.service.listening && (panel.service.serialOpen || serialPort.currentIndex >= 0)
                            onClicked: {
                                if (panel.service.serialOpen) panel.service.closeSerial()
                                else panel.service.openSerial(serialPort.currentText)
                            }
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: !panel.service ? qsTr("身份服务未装配") : panel.service.listening ? qsTr("停止 TCP 监听后可打开串口") : panel.service.status
                        color: metrics.textMain
                        wrapMode: Text.Wrap
                    }
                    TouchButton {
                        text: qsTr("读取网络配置")
                        enabled: panel.service && panel.service.serialOpen && !panel.service.busy && !panel.networkConfirming
                        onClicked: {
                            panel.clearNetworkFields()
                            panel.service.readNetwork()
                        }
                    }
                    Label {
                        visible: panel.service && panel.service.readValid && panel.service.serialOpen
                        text: panel.service ? qsTr("板卡 UID %1 · 配置修订 %2")
                            .arg(panel.service.identity.uid || "—").arg(panel.service.identity.revision ?? "—") : ""
                        color: metrics.textMain
                    }
                    GridLayout {
                        columns: 2
                        Layout.fillWidth: true
                        enabled: panel.service && panel.service.serialOpen && panel.service.readValid
                                 && !panel.service.busy && !panel.networkConfirming
                        Label { text: qsTr("MAC"); color: metrics.textMain }
                        TouchTextField {
                            id: mac
                            Layout.fillWidth: true
                            validator: RegularExpressionValidator {
                                regularExpression: /(?:[0-9a-fA-F]{2}:){5}[0-9a-fA-F]{2}/
                            }
                        }
                        Label { text: qsTr("IPv4"); color: metrics.textMain }
                        Ipv4Field { id: ipv4 }
                        Label { text: qsTr("子网掩码"); color: metrics.textMain }
                        Ipv4Field { id: mask }
                        Label { text: qsTr("网关"); color: metrics.textMain }
                        Ipv4Field { id: gateway }
                        Label { text: qsTr("板号（boardId）"); color: metrics.textMain }
                        TouchTextField {
                            id: boardId
                            numericInput: true
                            validator: RegularExpressionValidator { regularExpression: /[1-8]/ }
                        }
                    }
                    Description {
                        text: qsTr("MAC 使用冒号分隔的 6 组十六进制数。IPv4、掩码和网关使用点分十进制，无网关填 0.0.0.0。板号为 1–8。")
                    }
                    RowLayout {
                        TouchButton {
                            visible: !panel.networkConfirming
                            text: qsTr("写入并固化")
                            highlighted: true
                            enabled: panel.service && panel.service.serialOpen && panel.service.readValid
                                     && !panel.service.busy && panel.networkInputValid
                            onClicked: panel.networkConfirming = true
                        }
                        TouchButton {
                            visible: panel.networkConfirming
                            text: qsTr("确认写入")
                            highlighted: true
                            onClicked: {
                                panel.networkConfirming = false
                                panel.service.writeNetwork(mac.text, ipv4.text, mask.text, gateway.text, Number(boardId.text))
                            }
                        }
                        TouchButton {
                            visible: panel.networkConfirming
                            text: qsTr("取消")
                            onClicked: panel.networkConfirming = false
                        }
                    }
                }
            }

            PanelCard {
                contentItem: ColumnLayout {
                    spacing: metrics.spaceM
                    Heading { text: qsTr("TCP 验证") }
                    Description { text: qsTr("板卡重启并接入网线后，启动与板卡目标端口一致的监听，查看连接和心跳。") }
                    Label { text: qsTr("监听端口"); color: metrics.textMain }
                    RowLayout {
                        Layout.fillWidth: true
                        TouchSpinBox {
                            id: port
                            objectName: "identityPort"
                            from: 1
                            to: 65535
                            value: 6000
                            editable: true
                            textFromValue: value => String(value)
                            valueFromText: value => Number(value)
                            enabled: panel.service && !panel.service.listening && !panel.service.serialOpen
                        }
                        TouchButton {
                            objectName: "identityStartListening"
                            visible: !panel.service?.listening
                            text: qsTr("启动监听")
                            highlighted: true
                            enabled: panel.service && !panel.service.serialOpen
                            onClicked: {
                                panel.service.startListening(port.value)
                                panel.tcpStartError = panel.service.listening ? "" : panel.service.status
                            }
                        }
                        TouchButton {
                            objectName: "identityStopListening"
                            visible: panel.service?.listening ?? false
                            text: qsTr("停止监听")
                            onClicked: panel.service.stopListening()
                        }
                    }
                    Description {
                        objectName: "identityStatus"
                        text: !panel.service ? qsTr("身份服务未装配")
                            : panel.service.serialOpen ? qsTr("关闭串口后可启动 TCP 监听")
                            : panel.service.listening ? panel.service.status : panel.tcpStartError || qsTr("未监听")
                    }
                    Description {
                        text: qsTr("已连接 %1 块板卡 · 已收到有效心跳 %2 块")
                            .arg(panel.peers.length).arg(panel.peers.filter(peer => peer.boardId > 0).length)
                    }
                    TouchComboBox {
                        objectName: "identityPeers"
                        Layout.fillWidth: true
                        model: panel.peers
                        textRole: "label"
                        valueRole: "id"
                        enabled: panel.peers.length > 0
                        currentIndex: panel.service ? indexOfValue(panel.service.selectedPeer) : -1
                        onActivated: panel.service.selectedPeer = currentValue
                    }
                    Description {
                        text: !panel.selectedPeer ? qsTr("选择已连接的板卡可查看板号")
                            : panel.selectedPeer.boardId > 0 ? qsTr("已收到心跳 · 板号 %1").arg(panel.selectedPeer.boardId)
                            : qsTr("TCP 已连接 · 等待有效心跳")
                    }
                }
            }
        }
    }
}
