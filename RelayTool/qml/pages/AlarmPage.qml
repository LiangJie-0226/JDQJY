import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
import "../components"

Item {
    id: page
    objectName: "alarmPage"
    property Theme theme: Theme { }
    property Item view
    property int curCh: 0
    property bool configExpanded: false
    property string feedback: ""
    property bool feedbackError: false
    property var activeItems: view ? view.alarmActive : []
    property int eventFilter: 0
    readonly property var events: {
        const source = view ? view.alarmEvents : []
        return source.filter(function(e) { return page.eventFilter === 0 || (page.eventFilter === 1 ? e.active : !e.active) })
    }
    readonly property bool validLimits: [lowField.text, highField.text, deadField.text, delayField.text].every(function(t) { return t.trim().length > 0 && isFinite(Number(t)) })
        && Number(lowField.text) < Number(highField.text) && Number(deadField.text) >= 0
        && 2 * Number(deadField.text) <= Number(highField.text) - Number(lowField.text)
        && Number(delayField.text) >= 1 && Number(delayField.text) % 1 === 0 && Number(delayField.text) <= 1000000

    readonly property string limitUnit: curCh < 16 ? "V" : "mA"
    readonly property bool monitoring: ctrl.state === "collecting"
    property int monitoringRevision: 0
    readonly property bool anyEnabled: {
        if(!view) return false
        const updates=page.monitoringRevision
        for(let ch=0;ch<32;++ch) if(view.alarmConfig(ch)[0])return true
        return false
    }
    readonly property string monitoringText: !monitoring ? qsTr("待机，尚未监测") : anyEnabled ? qsTr("暂无活动报警，持续监测中") : qsTr("报警监测未启用，请配置通道限值")
    onConfigExpandedChanged: { if(configExpanded) configDrawer.open(); else configDrawer.close() }
    Drawer {
        id: configDrawer
        objectName: "alarmConfigDrawer"
        edge: Qt.RightEdge
        width: Math.min(540,page.width-24)
        height: page.Window.window ? page.Window.window.height : page.height
        modal: true; dragMargin: 0
        onClosed: page.configExpanded=false
        background: Rectangle { color: theme.cardBg; border.color: theme.border }
        ScrollView {
            id: configScroll
            anchors.fill: parent; anchors.margins: 12
            contentWidth: availableWidth
            Rectangle {
                width: configScroll.availableWidth
                height: config.implicitHeight + 24
                color: theme.cardBg; radius: theme.radius; border.color: theme.border
                ColumnLayout {
                    id: config
                    anchors.fill: parent; anchors.margins: 12
                    spacing: 10
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: qsTr("报警限值"); color: theme.textMain; font.bold: true; font.pixelSize: theme.fontTitle }
                        Item { Layout.fillWidth: true }
                        IconButton { symbol: "right"; text: qsTr("关闭"); onClicked: page.configExpanded=false }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        TouchComboBox {
                            objectName: "alarmChannel"
                            Layout.fillWidth: true
                            model: { const language=ctrl.language; const a=[]; for(let i=0;i<32;++i) a.push(view ? view.channelName(i) : "AI"+i); return a }
                            onActivated: function(index) { page.curCh=index; page.loadConfig() }
                        }
                        TouchCheckBox { id: enableCheck; text: qsTr("启用"); objectName: "alarmEnabled" }
                        TouchButton {
                            objectName: "applyAlarm"
                            text: qsTr("应用"); highlighted: true
                            enabled: view && page.validLimits
                            onClicked: {
                                const divisor=page.curCh < 16 ? 1 : 1000
                                view.setAlarmConfig(page.curCh,enableCheck.checked,Number(lowField.text)/divisor,Number(highField.text)/divisor,Number(deadField.text)/divisor,Number(delayField.text))
                                page.monitoringRevision++; page.feedbackError=false; page.feedback=qsTr("当前通道限值已应用")
                            }
                        }
                    }
                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 16; rowSpacing: 8
                        Field { id: lowField; inputName: "alarmLow"; label: qsTr("下限") + " (" + page.limitUnit + ")"; Layout.fillWidth: true }
                        Field { id: highField; inputName: "alarmHigh"; label: qsTr("上限") + " (" + page.limitUnit + ")"; Layout.fillWidth: true }
                        Field { id: deadField; inputName: "alarmDeadband"; label: qsTr("恢复死区") + " (" + page.limitUnit + ")"; Layout.fillWidth: true }
                        Field { id: delayField; inputName: "alarmDelay"; label: qsTr("连续越限块数"); Layout.fillWidth: true }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: !page.validLimits ? qsTr("下限须小于上限；死区不超过量程一半；连续块数须为正整数。") : page.feedback.length ? page.feedback : qsTr("按块内极值检测；返回死区内恢复。阈值单位与通道校准后的显示单位一致。")
                        color: !page.validLimits ? theme.error : page.feedback.length ? theme.running : theme.textWeak
                        font.pixelSize: theme.fontCaption; wrapMode: Text.Wrap
                    }
                }
            }
        }
    }

    function eventReading(event) {
        const factor=event.channel >= 16 ? 1000 : 1
        const unit=event.channel >= 16 ? " mA" : " V"
        return Number(event.value*factor).toPrecision(4) + " / " + Number(event.limit*factor).toPrecision(4) + unit
    }
    function loadConfig() {
        if (!view) return
        const c = view.alarmConfig(curCh)
        const factor=curCh < 16 ? 1 : 1000
        enableCheck.checked = c[0]; lowField.text = c[1]*factor; highField.text = c[2]*factor
        deadField.text = c[3]*factor; delayField.text = c[4]
        feedback = ""
    }
    Component.onCompleted: loadConfig()
    Timer {
        interval: 1000
        running: page.visible && view
        repeat: true
        onTriggered: { page.activeItems = view.alarmActive; page.monitoringRevision++ }
    }
    Connections {
        target: view
        function onAlarmActiveChanged() { page.activeItems = view.alarmActive }
    }
    component Field: ColumnLayout {
        property alias label: caption.text
        property alias text: input.text
        property alias inputName: input.objectName
        spacing: 4
        Label { id: caption; color: theme.textSub; font.pixelSize: theme.fontCaption }
        TouchTextField { id: input; numericInput: true; Layout.fillWidth: true }
    }
    component Badge: Rectangle {
        property alias text: badgeLabel.text
        property color tone: theme.error
        implicitWidth: badgeLabel.implicitWidth + 18
        implicitHeight: theme.touch ? 30 : 24
        radius: 4
        color: Qt.rgba(tone.r, tone.g, tone.b, theme.dark ? 0.18 : 0.10)
        Label { id: badgeLabel; anchors.centerIn: parent; color: parent.tone; font.pixelSize: theme.fontCaption; font.bold: true }
    }
    Flickable {
        anchors.fill: parent
        clip: true
        contentWidth: width
        contentHeight: content.height
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { }
        ColumnLayout {
            id: content
            width: parent.width
            height: Math.max(page.height, implicitHeight)
            spacing: theme.spaceM
            RowLayout {
                Layout.fillWidth: true
                Label { text: qsTr("报警事件"); color: theme.textMain; font.bold: true; font.pixelSize: theme.fontTitle }
                Label { text: qsTr("越限监测 · 触发与恢复记录"); color: theme.textWeak; font.pixelSize: theme.fontCaption; Layout.fillWidth: true; elide: Text.ElideRight }
                IconButton { objectName: "alarmConfigToggle"; symbol: "settings"; text: page.configExpanded ? qsTr("收起限值配置") : qsTr("限值配置"); checkable: true; checked: page.configExpanded; onClicked: page.configExpanded = !page.configExpanded }
            }
            RowLayout {
                Layout.fillWidth: true
                Label { text: qsTr("当前报警"); color: theme.textMain; font.bold: true; font.pixelSize: theme.fontTitle }
                Badge { text: view && view.alarmActiveCount ? view.alarmActiveCount + qsTr(" 路激活") : !page.monitoring ? qsTr("待机") : page.anyEnabled ? qsTr("监测中") : qsTr("未启用"); tone: view && view.alarmActiveCount ? theme.error : page.monitoring && page.anyEnabled ? theme.running : theme.textWeak }
                Item { Layout.fillWidth: true }
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: view && view.alarmActiveCount ? Math.min(3,view.alarmActiveCount)*(theme.rowHeight+6)+16 : theme.rowHeight+8
                color: theme.cardBg; radius: theme.radius
                border.color: view && view.alarmActiveCount ? theme.error : theme.border
                ListView {
                    id: activeView
                    objectName: "activeAlarmList"
                    anchors.fill: parent; anchors.margins: 8
                    model: page.activeItems; spacing: 6; clip: true
                    ScrollBar.vertical: ScrollBar { }
                    Label { anchors.centerIn: parent; visible: activeView.count === 0; objectName: "alarmMonitoringStatus"; text: page.monitoringText; color: theme.textWeak; font.pixelSize: theme.fontBody }
                    delegate: Rectangle {
                        required property var modelData
                        width: activeView.width; height: theme.rowHeight; radius: 4; color: theme.errorBg
                        RowLayout {
                            anchors.fill: parent; anchors.margins: 6; spacing: 12
                            Rectangle { width: 3; Layout.fillHeight: true; radius: 1; color: theme.error }
                            Label { text: modelData.name; color: theme.textMain; font.bold: true; Layout.fillWidth: true; elide: Text.ElideRight }
                            Badge { text: modelData.kind + qsTr("越限") }
                            Label { text: modelData.since; color: theme.textSub; font.family: "Consolas" }
                            Label { text: modelData.secs.toFixed(1)+" s"; color: theme.error; Layout.preferredWidth: 90; horizontalAlignment: Text.AlignRight }
                        }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Label { text: qsTr("事件记录"); color: theme.textMain; font.bold: true; font.pixelSize: theme.fontTitle }
                Label { text: page.events.length + qsTr(" 条"); color: theme.textWeak; font.pixelSize: theme.fontCaption }
                Item { Layout.fillWidth: true }
                TouchComboBox { objectName: "alarmEventFilter"; model: [qsTr("全部事件"),qsTr("仅触发"),qsTr("仅恢复")]; onActivated: function(index) { page.eventFilter=index } }
                IconButton { symbol: "reset"; text: qsTr("清空历史"); enabled: view && view.alarmEvents.length > 0; onClicked: clearDialog.open() }
            }
            Rectangle {
                Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 190
                color: theme.cardBg; radius: theme.radius; border.color: theme.border
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 1; spacing: 0
                    Rectangle {
                        Layout.fillWidth: true; height: theme.touch ? 36 : 30; color: theme.tableHead
                        RowLayout {
                            anchors.fill: parent; anchors.leftMargin: 16; anchors.rightMargin: 16; spacing: 16
                            Label { text: qsTr("时间"); color: theme.textSub; Layout.preferredWidth: 120; font.pixelSize: theme.fontCaption }
                            Label { text: qsTr("通道"); color: theme.textSub; Layout.fillWidth: true; font.pixelSize: theme.fontCaption }
                            Label { text: qsTr("测量值 / 阈值"); color: theme.textSub; Layout.preferredWidth: page.width < 900 ? 155 : 220; font.pixelSize: theme.fontCaption }
                            Label { text: qsTr("状态 / 越限类型"); color: theme.textSub; Layout.preferredWidth: 180; font.pixelSize: theme.fontCaption }
                        }
                    }
                    ListView {
                        id: eventView
                        objectName: "alarmEventList"
                        Layout.fillWidth: true; Layout.fillHeight: true; clip: true
                        model: page.events
                        ScrollBar.vertical: ScrollBar { }
                        Label { anchors.centerIn: parent; visible: eventView.count === 0; text: qsTr("暂无符合条件的事件"); color: theme.textWeak }
                        delegate: Rectangle {
                            required property var modelData
                            required property int index
                            width: eventView.width; height: theme.rowHeight
                            color: index%2 ? theme.cardAlt : theme.cardBg
                            RowLayout {
                                anchors.fill: parent; anchors.leftMargin: 16; anchors.rightMargin: 16; spacing: 16
                                Label { text: modelData.time; color: theme.textSub; font.family: "Consolas"; Layout.preferredWidth: 120 }
                                Label { text: modelData.name; color: theme.textMain; font.bold: true; Layout.fillWidth: true; elide: Text.ElideRight }
                                Label { text: page.eventReading(modelData); color: theme.textSub; font.family: "Consolas"; Layout.preferredWidth: page.width < 900 ? 155 : 220; elide: Text.ElideRight }
                                RowLayout {
                                    Layout.preferredWidth: 180
                                    Badge { text: modelData.active ? qsTr("触发") : qsTr("恢复"); tone: modelData.active ? theme.error : theme.running }
                                    Label { text: modelData.kind+qsTr("报警"); color: theme.textSub }
                                    Item { Layout.fillWidth: true }
                                }
                            }
                        }
                    }
                }
            }
            Label { text: qsTr("最新事件优先，最多保留 500 条。清空历史不会解除当前报警。"); color: theme.textWeak; font.pixelSize: theme.fontCaption; Layout.fillWidth: true; wrapMode: Text.Wrap }
        }
    }
    Dialog {
        id: clearDialog
        objectName: "clearDialog"
        implicitWidth: 460
        width: Math.min(implicitWidth, page.width - 24)
        modal: true; anchors.centerIn: parent
        title: qsTr("清空报警历史？")
        standardButtons: Dialog.Ok | Dialog.Cancel
        onAccepted: if(view) view.clearAlarmEvents()
        background: Rectangle { color: theme.cardBg; radius: theme.radius; border.color: theme.border }
        contentItem: Label { wrapMode: Text.Wrap; text: qsTr("历史事件清空后无法恢复，当前报警继续监测。"); color: theme.textMain }
    }
}
