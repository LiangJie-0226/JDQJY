/* 作者 Liangjie；创建日期：2026-10-29。身份写入完成后由通信服务回读核对。 */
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
    property int previousPeer: -1
    property var pending: ({})
    property bool confirming: false
    onVisibleChanged: if (!visible) confirming = false
    function clear() { sn.text = ""; kind.text = ""; hardware.text = ""; date.text = ""; panel.confirming = false }
    function submit() {
        if (service && service.readValid && !service.busy && service.selectedPeer === pending.peer && service.identity.revision === pending.revision)
            service.writeIdentity(pending.sn, pending.boardType, pending.hardwareVersion, pending.productionDate)
    }
    Connections {
        target: panel.service
        ignoreUnknownSignals: true
        function onChanged() {
            if (!panel.service) return
            if (panel.previousPeer !== panel.service.selectedPeer || !panel.service.readValid) panel.clear()
            panel.previousPeer = panel.service.selectedPeer
            if (panel.service.busy) panel.confirming = false
        }
        function onIdentityRead() {
            const value = panel.service.identity
            sn.text = value.sn || ""; kind.text = value.boardType || ""
            hardware.text = value.hardwareVersion || ""; date.text = value.productionDate || ""
        }
    }
    ScrollView {
        anchors.fill: parent
        anchors.margins: metrics.spaceL
        id: scroll
        clip: true
        ColumnLayout {
            width: scroll.availableWidth
            spacing: metrics.spaceM
            Label { color: metrics.textMain; text: qsTr("板卡身份"); font.pixelSize: metrics.fontTitle; font.bold: true }
            Label { color: metrics.textMain; text: qsTr("手动启动监听，等待板卡主动连接。"); Layout.fillWidth: true; wrapMode: Text.Wrap }
            RowLayout {
                Label { color: metrics.textMain; text: qsTr("端口") }
                TouchSpinBox { id: port; objectName: "identityPort"; from: 1; to: 65535; value: 6000; editable: true; textFromValue: function(value) { return String(value) }; valueFromText: function(text) { return Number(text) }; enabled: panel.service && !panel.service.listening }
                TouchButton { Layout.minimumWidth: metrics.touch ? 140 : 100; objectName: "identityStartListening"; text: qsTr("启动监听"); highlighted: true; enabled: panel.service && !panel.service.listening; onClicked: panel.service.startListening(port.value) }
                TouchButton { Layout.minimumWidth: metrics.touch ? 140 : 100; objectName: "identityStopListening"; text: qsTr("停止监听"); enabled: panel.service && panel.service.listening; onClicked: panel.service.stopListening() }
            }
            Label { color: metrics.textMain; objectName: "identityStatus"; text: panel.service ? panel.service.status : qsTr("身份服务未装配"); Layout.fillWidth: true; wrapMode: Text.Wrap }
            TouchComboBox {
                objectName: "identityPeers"; Layout.fillWidth: true
                model: panel.service ? panel.service.peers : []
                textRole: "label"; valueRole: "id"
                enabled: panel.service && !panel.service.busy
                currentIndex: panel.service ? indexOfValue(panel.service.selectedPeer) : -1
                onActivated: panel.service.selectedPeer = currentValue
            }
            TouchButton { Layout.minimumWidth: metrics.touch ? 140 : 100; objectName: "identityRead"; text: qsTr("读取身份"); enabled: panel.service && panel.service.selectedPeer >= 0 && !panel.service.busy; onClicked: panel.service.readIdentity() }
            Label { color: metrics.textMain;
                Layout.fillWidth: true; wrapMode: Text.Wrap
                text: panel.service && panel.service.readValid ? qsTr("当前固化：SN=%1，板型=%2，硬件=%3，日期=%4，修订=%5").arg(panel.service.identity.sn || qsTr("未写入")).arg(panel.service.identity.boardType || "—").arg(panel.service.identity.hardwareVersion || "—").arg(panel.service.identity.productionDate || "—").arg(panel.service.identity.revision || 0) : qsTr("请先读取所选板卡身份")
            }
            GridLayout {
                columns: 2; Layout.fillWidth: true
                enabled: panel.service && panel.service.readValid && !panel.service.busy
                Label { color: metrics.textMain; text: qsTr("SN（必填）") }
                TouchTextField { id: sn; objectName: "identitySn"; maximumLength: 32; Layout.fillWidth: true }
                Label { color: metrics.textMain; text: qsTr("板型") }
                TouchTextField { id: kind; objectName: "identityBoardType"; maximumLength: 32; Layout.fillWidth: true }
                Label { color: metrics.textMain; text: qsTr("硬件版本") }
                TouchTextField { id: hardware; objectName: "identityHardwareVersion"; maximumLength: 32; Layout.fillWidth: true }
                Label { color: metrics.textMain; text: qsTr("生产日期") }
                TouchTextField { id: date; objectName: "identityProductionDate"; maximumLength: 10; placeholderText: "YYYY-MM-DD"; Layout.fillWidth: true }
            }
            Label { color: metrics.textMain; text: qsTr("编号、板型和版本支持字母、数字、下划线、连字符和点。"); Layout.fillWidth: true; wrapMode: Text.Wrap }
            Rectangle {
                objectName: "identityOverwriteConfirmation"
                visible: panel.confirming
                Layout.fillWidth: true
                implicitHeight: review.implicitHeight + metrics.spaceL * 2
                color: metrics.cardAlt
                radius: metrics.radius
                border.color: metrics.border
                ColumnLayout {
                    id: review
                    anchors.left: parent.left; anchors.right: parent.right
                    anchors.top: parent.top; anchors.margins: metrics.spaceL
                    Label { color: metrics.textMain; text: qsTr("确认覆盖板卡身份"); font.bold: true }
                    Label {
                        Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; color: metrics.textSub
                        text: panel.service ? qsTr("连接：%1\nSN：%2 → %3\n板型：%4 → %5\n硬件：%6 → %7\n日期：%8 → %9").arg(panel.pending.peer).arg(panel.service.identity.sn || "—").arg(panel.pending.sn || "—").arg(panel.service.identity.boardType || "—").arg(panel.pending.boardType || "—").arg(panel.service.identity.hardwareVersion || "—").arg(panel.pending.hardwareVersion || "—").arg(panel.service.identity.productionDate || "—").arg(panel.pending.productionDate || "—") : ""
                    }
                    RowLayout {
                        TouchButton { Layout.minimumWidth: metrics.touch ? 140 : 100; objectName: "identityConfirmWrite"; text: qsTr("确认覆盖"); highlighted: true; onClicked: { panel.confirming = false; panel.submit() } }
                        TouchButton { Layout.minimumWidth: metrics.touch ? 140 : 100; objectName: "identityCancelWrite"; text: qsTr("取消"); onClicked: panel.confirming = false }
                    }
                }
            }
            TouchButton { Layout.minimumWidth: metrics.touch ? 140 : 100;
                objectName: "identityWrite"; text: qsTr("写入并固化"); highlighted: true
                visible: !panel.confirming
                enabled: panel.service && panel.service.readValid && !panel.service.busy && sn.text.length > 0
                onClicked: {
                    panel.pending = {peer: panel.service.selectedPeer, revision: panel.service.identity.revision, sn: sn.text, boardType: kind.text, hardwareVersion: hardware.text, productionDate: date.text}
                    if (panel.service.identity.sn) panel.confirming = true
                    else panel.submit()
                }
            }
        }
    }
}
