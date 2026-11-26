import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
import "../components"

/** 开关量采集页（产品化）：16路状态面板（统计行）+ 变位历史表格（表头/斑马纹/空态）。
 *  数据来自 ctrl.diMask；变位检测在 onDiMaskChanged 中异或比对。 */
Item {
    id: page
    objectName: "diPage"
    property Theme theme: Theme { }
    // Keep a snapshot: binding this to diMask updates it before the change handler.
    property int prevMask: 0
    Component.onCompleted: prevMask = ctrl.diMask
    property int edgeCount: 0

    ListModel { id: edgeModel }

    Connections {
        target: ctrl
        function onDiMaskChanged() {
            const diff = ctrl.diMask ^ page.prevMask
            if (diff === 0) return
            const now = new Date()
            const stamp = String(now.getHours()).padStart(2, "0") + ":" +
                          String(now.getMinutes()).padStart(2, "0") + ":" +
                          String(now.getSeconds()).padStart(2, "0") + "." +
                          String(now.getMilliseconds()).padStart(3, "0")
            for (let b = 0; b < 16; ++b) {
                if (diff & (1 << b)) {
                    edgeModel.insert(0, {
                        time: stamp,
                        name: "P" + Math.floor(b / 2) + "." + (b % 2),
                        dir: ((ctrl.diMask >> b) & 1) ? qsTr("▲ 上升沿 0→1") : qsTr("▼ 下降沿 1→0"),
                        rising: ((ctrl.diMask >> b) & 1) === 1
                    })
                    page.edgeCount++
                }
            }
            page.prevMask = ctrl.diMask
            while (edgeModel.count > 500) edgeModel.remove(edgeModel.count - 1)
        }
    }

    function clearHistory() {
        edgeModel.clear()
        edgeCount = 0
        prevMask = ctrl.diMask
    }

    function highCount() {
        let n = 0, m = ctrl.diMask
        for (let b = 0; b < 16; ++b) if (m & (1 << b)) ++n
        return n
    }

    // 单个通道格
    component DiCell: Rectangle {
        id: cell
        property int idx: 0
        readonly property bool high: (ctrl.diMask >> idx) & 1
        radius: theme.radius
        color: high ? theme.runningBg : theme.cardBg
        border.color: high ? theme.running : theme.border
        border.width: high ? 2 : 1

        ColumnLayout {
            anchors.centerIn: parent
            spacing: 2
            Rectangle {
                Layout.alignment: Qt.AlignHCenter
                width: 26; height: 26; radius: 13
                color: cell.high ? theme.running : "#cfd4d9"
                border.width: 1
                border.color: "#aab0b6"
            }
            Text {
                Layout.alignment: Qt.AlignHCenter
                text: "P" + Math.floor(idx / 2) + "." + (idx % 2)
                font.pixelSize: 12
                font.bold: true
                color: theme.textMain
            }
            Text {
                Layout.alignment: Qt.AlignHCenter
                text: cell.high ? qsTr("高电平") : qsTr("低电平")
                font.pixelSize: theme.fontCaption
                color: cell.high ? theme.running : theme.textWeak
            }
        }
    }

    Flickable {
        anchors.fill: parent
        contentWidth: width
        contentHeight: pageContent.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { }
    ColumnLayout {
        id: pageContent
        width: parent.width
        height: Math.max(page.height, implicitHeight)
        spacing: theme.spaceS

        // 标题 + 统计行
        RowLayout {
            Layout.fillWidth: true
            spacing: theme.spaceM
            Label {
                text: page.width < 1100 ? qsTr("开关量输入") : qsTr("开关量输入（16路 TTL）")
                font.bold: true
                font.pixelSize: theme.fontTitle
                color: theme.textMain
            }
            Rectangle { // 采集状态
                id: diStatus
                visible: page.width >= 1100
                radius: height / 2
                implicitHeight: 22
                implicitWidth: diStatusText.implicitWidth + 18
                readonly property bool busy: ctrl.state === "collecting"
                color: busy ? theme.runningBg : theme.cardAlt
                border.color: busy ? theme.running : theme.border
                Text {
                    id: diStatusText
                    anchors.centerIn: parent
                    text: diStatus.busy ? qsTr("● 实时刷新中") : qsTr("○ 待机（开始采集后刷新）")
                    color: diStatus.busy ? theme.running : theme.textSub
                    font.pixelSize: theme.fontCaption
                }
            }
            Item { Layout.fillWidth: true }
            Label { text: qsTr("高电平："); color: theme.textSub; font.pixelSize: theme.fontCaption }
            Label { text: highCount() + " / 16"; color: theme.textMain; font.bold: true; font.pixelSize: theme.fontBody }
            Rectangle { width: 1; height: 14; color: theme.border }
            Label { text: qsTr("累计变位："); color: theme.textSub; font.pixelSize: theme.fontCaption }
            Label { text: page.edgeCount; color: theme.textMain; font.bold: true; font.pixelSize: theme.fontBody }
            TouchButton { text: qsTr("清空历史"); onClicked: page.clearHistory() }
        }

        // 16路状态面板
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 210
            color: theme.cardBg
            radius: theme.radius
            border.color: theme.border

            GridLayout {
                anchors.fill: parent
                anchors.margins: theme.spaceS
                columns: 8
                rows: 2
                columnSpacing: theme.spaceS
                rowSpacing: theme.spaceS

                Repeater {
                    model: 16
                    delegate: DiCell { idx: index; Layout.fillWidth: true; Layout.fillHeight: true }
                }
            }
        }

        // 变位历史表格
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 180
            color: theme.cardBg
            radius: theme.radius
            border.color: theme.border
            clip: true

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                Rectangle {
                    Layout.fillWidth: true
                    height: 30
                    color: theme.tableHead
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        spacing: 16
                        Label { text: qsTr("时间"); font.bold: true; font.pixelSize: theme.fontCaption; color: theme.textSub; Layout.preferredWidth: 100 }
                        Label { text: qsTr("通道"); font.bold: true; font.pixelSize: theme.fontCaption; color: theme.textSub; Layout.preferredWidth: 60 }
                        Label { text: qsTr("变位"); font.bold: true; font.pixelSize: theme.fontCaption; color: theme.textSub }
                    }
                }
                Rectangle { Layout.fillWidth: true; height: 1; color: theme.borderLight }

                ListView {
                    id: edgeList
                    objectName: "diEdgeList"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: edgeModel
                    ScrollBar.vertical: ScrollBar { }

                    // 空状态
                    Text {
                        anchors.centerIn: parent
                        visible: edgeModel.count === 0
                        text: ctrl.state === "collecting" ? qsTr("暂无变位记录（信号未翻转）") : qsTr("开始采集后此处记录变位事件")
                        color: theme.textWeak
                        font.pixelSize: theme.fontBody
                    }

                    delegate: Rectangle {
                        width: edgeList.width
                        height: 28
                        color: index % 2 === 0 ? theme.cardBg : theme.zebra
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            spacing: 16
                            Text { text: model.time; color: theme.textSub; font.pixelSize: theme.fontBody; font.family: "Consolas"; Layout.preferredWidth: 100 }
                            Text { text: model.name; color: theme.textMain; font.bold: true; font.pixelSize: theme.fontBody; Layout.preferredWidth: 60 }
                            Text {
                                text: model.dir
                                color: model.rising ? theme.running : theme.error
                                font.pixelSize: theme.fontBody
                            }
                        }
                    }
                }
            }
        }
    }
    }
}
