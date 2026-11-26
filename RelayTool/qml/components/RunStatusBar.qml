import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."

Rectangle {
    id: bar
    objectName: "runStatusBar"
    Theme { id: theme }
    implicitHeight: theme.controlHeight
    color: theme.cardBg
    readonly property bool active: ctrl.state === "collecting" || ctrl.state === "replaying"
    readonly property bool compact: width < 1100
    readonly property string rate: ctrl.actualSampleRate > 0 ? String(ctrl.actualSampleRate) : "—"
    readonly property string points: ctrl.totalPoints > 0 ? String(ctrl.totalPoints) : "—"
    readonly property string buffer: active ? String(ctrl.bufferLeft) : "—"
    readonly property string speed: active ? ctrl.receiveSpeed.toFixed(1) : "—"
    readonly property string fileName: ctrl.csvFile ? ctrl.csvFile.replace(/^.*[\\/]/, "") : "—"
    readonly property string details: qsTr("实际采样率：%1 S/s/通道\n已采点数：%2 点/通道\n缓冲剩余：%3 点/通道\n接收速度：%4 点/s/通道\n记录文件：%5").arg(rate).arg(points).arg(buffer).arg(speed).arg(ctrl.csvFile || "—")
    Rectangle { width: parent.width; height: 1; color: theme.borderLight }
    readonly property string stateText: ctrl.state === "collecting" ? qsTr("采集中") : ctrl.state === "replaying" ? qsTr("回放中") : ctrl.state === "stopping" ? qsTr("停止中") : qsTr("待机")
    readonly property color stateTone: ctrl.state === "stopping" ? theme.warning : active ? theme.running : theme.textWeak
    readonly property string shortRate: ctrl.actualSampleRate > 0 ? (ctrl.actualSampleRate >= 1000 ? (ctrl.actualSampleRate/1000).toFixed(2)+" kS/s" : rate+" S/s") : "— S/s"
    readonly property string recordText: ctrl.csvFile ? (active ? (ctrl.recordFormat === 2 ? "CSV+BIN" : ctrl.recordFormat === 1 ? "BIN" : "CSV") + qsTr(" 录制中") : qsTr("已保存记录")) : qsTr("未记录")
    function compactNumber(n) { return n >= 1000000 ? (n/1000000).toFixed(2)+"M" : n >= 1000 ? (n/1000).toFixed(2)+"k" : String(n) }
    RowLayout {
        anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 6
        spacing: bar.compact ? 10 : 18
        Rectangle { width: 7; height: 7; radius: 3.5; color: bar.stateTone }
        Label { text: bar.stateText; color: bar.stateTone; font.pixelSize: theme.fontCaption }
        Rectangle { width: 1; height: 14; color: theme.borderLight }
        Label { text: bar.shortRate + qsTr("/通道"); color: theme.textMain; font.pixelSize: theme.fontCaption; font.family: "Consolas" }
        Label {
            visible: !bar.compact
            text: qsTr("已采 %1 点/通道").arg(bar.compactNumber(ctrl.totalPoints))
            Layout.preferredWidth: 190; color: theme.textSub; font.pixelSize: theme.fontCaption; elide: Text.ElideRight
        }
        Item { Layout.fillWidth: true; Layout.minimumWidth: 0 }
        Label {
            visible: !bar.compact
            text: qsTr("缓存 %1").arg(bar.buffer)
            Layout.preferredWidth: 110; color: theme.textSub; font.pixelSize: theme.fontCaption; elide: Text.ElideRight
        }
        Label {
            visible: !bar.compact
            text: qsTr("实时接收 %1 点/s/通道").arg(bar.active ? bar.compactNumber(ctrl.receiveSpeed) : "—")
            Layout.preferredWidth: 235; color: theme.textSub; font.pixelSize: theme.fontCaption; elide: Text.ElideRight
        }
        Label {
            objectName: "recordStatusLabel"
            text: bar.recordText
            color: theme.textSub
            font.pixelSize: theme.fontCaption
        }
        IconButton {
            objectName: "runStatusDetailsButton"
            symbol: "info"
            text: qsTr("运行状态与记录文件详情")
            flat: true
            onClicked: statusDetails.open()
        }

    }
    Popup {
        id: statusDetails
        objectName: "runStatusDetails"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(560, parent ? parent.width - 32 : 560)
        height: Math.min(statusBody.implicitHeight + topPadding + bottomPadding, parent ? parent.height - 32 : 520)
        padding: 20
        modal: true
        focus: true
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 160 } }
        exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 100 } }
        background: Rectangle {
            radius: 10
            color: theme.cardBg
            border.color: theme.border
        }
        ScrollView {
            id: statusScroll
            anchors.fill: parent
            contentWidth: availableWidth
            ColumnLayout {
                id: statusBody
                width: statusScroll.availableWidth
                spacing: 16
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: qsTr("运行状态"); font.bold: true; font.pixelSize: theme.fontTitle; color: theme.textMain }
                    Item { Layout.fillWidth: true }
                    Rectangle {
                        implicitWidth: stateLabel.implicitWidth + 20
                        implicitHeight: 26
                        radius: 13
                        color: bar.active ? theme.runningBg : theme.cardAlt
                        Label {
                            id: stateLabel
                            anchors.centerIn: parent
                            text: ctrl.state === "replaying" ? qsTr("回放中") : bar.active ? qsTr("采集中") : ctrl.state === "stopping" ? qsTr("停止中") : qsTr("待机")
                            color: bar.active ? theme.running : theme.textSub
                            font.pixelSize: theme.fontCaption
                        }
                    }
                }
                Rectangle { Layout.fillWidth: true; height: 1; color: theme.borderLight }
                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    columnSpacing: 12
                    rowSpacing: 12
                    Repeater {
                        model: [
                            { label: qsTr("实际采样率"), value: bar.rate, unit: "S/s / " + qsTr("通道") },
                            { label: qsTr("已采点数"), value: bar.points, unit: qsTr("点 / 通道") },
                            { label: qsTr("缓冲剩余"), value: bar.buffer, unit: qsTr("点 / 通道") },
                            { label: qsTr("接收速度"), value: bar.speed, unit: qsTr("点/s / 通道") }
                        ]
                        delegate: Rectangle {
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            implicitHeight: theme.touch ? 108 : 92
                            radius: 8
                            color: theme.cardAlt
                            border.color: theme.borderLight
                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 4
                                Label { text: modelData.label; color: theme.textSub; font.pixelSize: theme.fontCaption }
                                Label {
                                    Layout.fillWidth: true
                                    text: modelData.value
                                    color: theme.textMain
                                    font.pixelSize: theme.touch ? 26 : 22
                                    font.bold: true
                                    elide: Text.ElideRight
                                }
                                Label { text: modelData.unit; color: theme.textWeak; font.pixelSize: theme.fontCaption }
                            }
                        }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    Label { text: qsTr("记录文件"); color: theme.textSub; font.pixelSize: theme.fontCaption }
                    TextEdit {
                        Layout.fillWidth: true
                        text: ctrl.csvFile || qsTr("暂无记录文件")
                        color: ctrl.csvFile ? theme.textMain : theme.textWeak
                        font.pixelSize: theme.fontBody
                        readOnly: true
                        selectByMouse: true
                        wrapMode: TextEdit.WrapAnywhere
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Item { Layout.fillWidth: true }
                    TouchButton { text: qsTr("关闭"); onClicked: statusDetails.close() }
                }
            }
        }
    }
}
