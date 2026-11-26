import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import JY5323 1.0
import ".."
import "../components"

/** 模拟量采集页：工具栏 + 波形图 + 右侧参数面板（自 Main.qml 迁移，逻辑不变）。 */
Item {
    id: page
    objectName: "analogPage"
    property Theme theme: Theme { }
    property alias wave: wave
    readonly property bool compact: width < 1260
    function openSettings() {
        if (compact) settingsDrawer.open()
        else panelCollapsed = !panelCollapsed
    }
    onCompactChanged: if (!compact) settingsDrawer.close()
    Drawer {
        id: settingsDrawer
        objectName: "settingsDrawer"
        edge: Qt.RightEdge
        width: Math.min(460, page.width - 24)
        height: page.Window.window ? page.Window.window.height : page.height
        y: 0
        modal: true
        dragMargin: 0
        background: Rectangle { color: theme.cardAlt }
        TouchButton {
            z: 2
            anchors.right: parent.right
            text: qsTr("完成设置")
            onClicked: settingsDrawer.close()
        }
    }
    property real panelExtent: panelCollapsed ? 0 : 500
    Behavior on panelExtent { NumberAnimation { duration: theme.motionNormal; easing.type: Easing.InOutCubic } }
    property bool panelCollapsed: false // ◂按钮：折叠右侧配置面板，波形占满全宽

    readonly property string stateText: {
        var names = { "idle": qsTr("待机"), "collecting": qsTr("采集中"), "stopping": qsTr("停止中") }
        return names[ctrl.state] || ctrl.state
    }

    // ===== 多路信号选择（最多8路同屏） =====
    property var channelChecked: {
        var a = []
        for (var i = 0; i < 32; ++i) a.push(i === 0)
        return a
    }
    readonly property var selectedChannels: {
        var s = []
        for (var i = 0; i < 32; ++i) if (channelChecked[i]) s.push(i)
        return s
    }
    readonly property int selectedCount: selectedChannels.length
    function chanName(ch) { const language = ctrl.language; return wave.channelName(ch) }
    function toggleChannel(index, on) {
        if (on === undefined) on = !channelChecked[index]
        if (on && !channelChecked[index] && selectedCount >= 8)
            return false
        var a = channelChecked.slice()
        a[index] = on
        if (!wave.setChannelEnabled(index, on))
            return false
        channelChecked = a
        return true
    }
    function setAnalysisChannel(channel) {
        if (page.channelChecked[channel]) wave.setMainChannel(channel)
    }
    function selectAllChannels(on) {
        for (var i = 0; i < 32; ++i) {
            if (!on) { if (channelChecked[i]) toggleChannel(i) }
            else if (selectedCount >= 8) break
            else if (!channelChecked[i]) toggleChannel(i)
        }
    }

    // 右侧面板回填与提交共用的参数打包
    property var channelNames: {
        var names = []
        for (var i = 0; i < 32; ++i)
            names.push("AI" + String(i).padStart(2, "0"))
        return names
    }
    // 采样率可选值：1024～20480，步进1024
    property var sampleRates: {
        var rates = []
        for (var k = 1; k <= 20; ++k)
            rates.push(1024 * k)
        return rates
    }
    property string errorBanner: ctrl.configError
    property string noticeKind: "error"
    property bool hasData: false
    property bool exporting: false
    function notify(message, kind) {
        noticeKind = kind
        errorBanner = message
    }
    function startAcquisition() {
        if (!idle) return
        notify("", "info")
        ctrl.startSampling(aliasField.text, sampleRates[sampleCombo.currentIndex],
                           rangeCombo.currentIndex, durationSpin.value,
                           blockSpin.value, pollSpin.value, csvCheck.checked, simCheck.checked)
    }
    property var ranges: [0.5, 1, 5, 10]
    property double yRange: ranges[rangeCombo.currentIndex]
    readonly property bool idle: ctrl.state === "idle"

    Connections {
        target: ctrl
        function onBlockReady(firstIndex, rate, interleaved) { page.hasData = interleaved.length > 0 || page.hasData }
        function onSamplingStopped(totalPoints, error) {
            if (!error.length && page.noticeKind === "error" && page.errorBanner.length) return;
            page.notify(error.length ? error : qsTr("采集已结束，共 %1 点/通道").arg(totalPoints), error.length ? "error" : "success")
        }
        function onSamplingStarted() {
            wave.replayValues = false;
            page.hasData = false
            wave.clear()
            wave.startEpochMs = ctrl.startEpochMs
        }
        function onErrorOccurred(message) {
            page.notify(Qt.formatDateTime(new Date(), "hh:mm:ss") + " " + message, "error")
        }
    }

    // 导出当前屏幕波形数据（保存文件对话框）
    FileDialog {
        id: exportDialog
        title: qsTr("导出当前屏幕数据（CSV）")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("CSV 文件 (*.csv)")]
        defaultSuffix: "csv"
        currentFile: "waveform_AI" + String(wave.mainChannel()).padStart(2, "0") + ".csv"
        onAccepted: { page.exporting = true; wave.exportCsvAsync(exportDialog.selectedFile) } // 后台线程写盘，完成经 exportFinished 回报
    }

    // 导出PNG报告（波形+测量框合成图）
    FileDialog {
        id: imageDialog
        title: qsTr("导出波形图片（PNG）")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("PNG 图片 (*.png)")]
        defaultSuffix: "png"
        currentFile: "waveform_AI" + String(wave.mainChannel()).padStart(2, "0") + ".png"
        onAccepted: {
            // 直接复用paint()渲染到QImage保存（grabToImage对QQuickPaintedItem离屏抓取为空，不可用）
            const ok = wave.exportPng(imageDialog.selectedFile)
            page.notify(ok ? qsTr("图片已导出：") + imageDialog.selectedFile
                           : qsTr("图片导出失败：") + imageDialog.selectedFile, ok ? "success" : "error")
        }
    }

    // 回放CSV（文件选择）
    FileDialog {
        id: replayDialog
        title: qsTr("选择要回放的CSV")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("CSV 文件 (*.csv)")]
        onAccepted: ctrl.replayCsv(replayDialog.selectedFile)
    }

    Connections {
        target: wave
        function onExportFinished(ok, path) {
            page.exporting = false
            page.notify((ok ? qsTr("波形已导出：") : qsTr("导出失败：")) + path, ok ? "success" : "error")
        }
    }
    Connections {
        target: ctrl
        function onReplayStarted(epochMs) {
            wave.replayValues = ctrl.replayCalibrated
            page.selectAllChannels(false)
            for (let i = 0; i < Math.min(8, ctrl.replayChannels.length); ++i) page.toggleChannel(ctrl.replayChannels[i], true)
            page.hasData = false
            wave.clear()
            wave.startEpochMs = epochMs
            page.notify(qsTr("回放中，切页和缩放照常可用"), "info")
        }
        function onReplayFinished(error) {
            page.notify(error.length ? error : qsTr("回放已结束"), error.length ? (error === "已中止" ? "warning" : "error") : "success")
        }
    }

    // 软件触发设置弹窗（非模态，可直接观察波形变化）
    Popup {
        enter: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 160; easing.type: Easing.OutCubic }
            NumberAnimation { property: "scale"; from: 0.98; to: 1; duration: 160; easing.type: Easing.OutCubic }
        }
        exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 100 } }
        id: trigPopup
        objectName: "triggerPopup"
        anchors.centerIn: parent
        width: Math.min(560, page.width - 24)
        height: Math.min(480, page.height - 16)
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        ScrollView {
            anchors.fill: parent
            contentWidth: availableWidth
        ColumnLayout {
            width: parent.width
            spacing: 8
            Label { objectName: "triggerAnalysisChannel"; text: qsTr("软件触发 — %1").arg(page.chanName(wave.primaryChannel)); font.bold: true; Layout.fillWidth: true; elide: Text.ElideRight }
            RowLayout {
                Label { text: qsTr("触发沿") }
                TouchComboBox {
                    id: trigEdgeCombo
                    Layout.fillWidth: true
                    model: [qsTr("上升沿 ↑"), qsTr("下降沿 ↓")]
                }
            }
            RowLayout {
                Label { text: qsTr("电平 (V)") }
                TouchTextField { numericInput: true;
                    id: trigLevelField
                    Layout.fillWidth: true
                    text: "0"
                    validator: DoubleValidator { locale: "C" }
                }
            }
            RowLayout {
                Label { text: qsTr("预触发 %") }
                TouchSpinBox {
                    id: trigPreSpin
                    Layout.fillWidth: true
                    from: 0; to: 95; value: 20
                    editable: true
                }
            }
            TouchCheckBox {
                text: qsTr("Auto 重新武装")
                checked: wave.triggerAuto
                onCheckedChanged: if (checked !== wave.triggerAuto) wave.triggerAuto = checked
                ToolTip.visible: hovered
                ToolTip.text: qsTr("命中后自动重新武装（示波器Normal模式习惯）；关闭=单次触发")
            }
            RowLayout {
                spacing: 8
                TouchButton {
                    text: qsTr("武装")
                    highlighted: true
                    onClicked: {
                        wave.armTrigger(trigEdgeCombo.currentIndex,
                                        parseFloat(trigLevelField.text) || 0,
                                        trigPreSpin.value)
                    }
                }
                TouchButton {
                    text: qsTr("解除")
                    onClicked: wave.disarmTrigger()
                }
                Item { Layout.fillWidth: true }
                Label {
                    text: wave.triggerArmed ? qsTr("已武装，等待过阈…") : ""
                    color: "#e53935"
                }
            }
        }
        }
    }

    Connections {
        target: wave
        function onTriggerFired(summary) {
            page.notify(qsTr("触发命中：") + summary, "info")
        }
    }

    // 通道多选弹窗（最多8路）
    Popup {
        enter: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 160; easing.type: Easing.OutCubic }
            NumberAnimation { property: "scale"; from: 0.98; to: 1; duration: 160; easing.type: Easing.OutCubic }
        }
        exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 100 } }
        modal: true
        id: chanPopup
        objectName: "channelPopup"
        anchors.centerIn: parent
        width: Math.min(760, page.width - 24)
        height: Math.min(540, page.height - 16)
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        property int group: 0
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 10
            spacing: 10
            RowLayout {
                Layout.fillWidth: true
                Label { text: qsTr("显示通道"); font.bold: true; font.pixelSize: theme.fontTitle }
                Label { objectName: "channelSelectionCount"; text: qsTr("已选 %1/8").arg(page.selectedCount); color: theme.primary }
                Item { Layout.fillWidth: true }
                IconButton { symbol: "reset"; text: qsTr("清空"); enabled: page.selectedCount > 0; onClicked: page.selectAllChannels(false) }
            }
            RowLayout {
                Repeater {
                    model: [qsTr("全部"), qsTr("电压"), qsTr("电流")]
                    delegate: TouchButton {
                        required property int index
                        required property string modelData
                        text: modelData; checkable: true; checked: chanPopup.group === index
                        onClicked: chanPopup.group = index
                    }
                }
                Item { Layout.fillWidth: true }
                TouchButton {
                    text: qsTr("选择本组前8路")
                    onClicked: {
                        page.selectAllChannels(false)
                        const first = chanPopup.group === 2 ? 16 : 0
                        for(let i=first;i<first+8;++i) page.toggleChannel(i,true)
                    }
                }
            }
            GridView {
                id: chanGrid
                objectName: "channelSelectionGrid"
                Layout.fillWidth: true; Layout.fillHeight: true
                clip: true
                model: chanPopup.group === 0 ? 32 : 16
                cellWidth: width / Math.max(1, Math.floor(width / (theme.touch ? 280 : 240)))
                cellHeight: theme.controlHeight + 8
                ScrollBar.vertical: ScrollBar { }
                delegate: TouchButton {
                    required property int index
                    readonly property int channel: index + (chanPopup.group === 2 ? 16 : 0)
                    width: chanGrid.cellWidth - 8; height: theme.controlHeight
                    topPadding: 0; bottomPadding: 0
                    checkable: true; checked: page.channelChecked[channel]
                    enabled: checked || page.selectedCount < 8
                    text: page.chanName(channel)
                    Accessible.name: text
                    onClicked: page.toggleChannel(channel,!page.channelChecked[channel])
                    background: Rectangle {
                        color: parent.checked ? Qt.rgba(theme.primary.r,theme.primary.g,theme.primary.b,0.12) : theme.cardAlt
                        border.color: parent.checked || parent.activeFocus ? theme.primary : theme.border
                        radius: theme.radius
                    }
                    palette.buttonText: theme.textMain
                    contentItem: RowLayout {
                        spacing: 8
                        Rectangle { width: 4; Layout.fillHeight: true; radius: 2; color: channel < 16 ? theme.voltageColor : theme.currentColor }
                        Label { text: page.chanName(channel); color: page.channelChecked[channel] || page.selectedCount < 8 ? theme.textMain : theme.textWeak; Layout.fillWidth: true; elide: Text.ElideRight; font.pixelSize: theme.fontBody }
                        Image { source: "qrc:/qml/icons/check.svg"; visible: page.channelChecked[channel]; Layout.preferredWidth: 18; Layout.preferredHeight: 18 }
                        IconButton {
                            objectName: "setAnalysisChannel" + channel
                            visible: page.selectedCount > 1 && page.channelChecked[channel]
                            symbol: "calibrate"
                            checked: wave.primaryChannel === channel
                            text: checked ? qsTr("当前分析通道") : qsTr("设为分析通道")
                            onClicked: page.setAnalysisChannel(channel)
                        }
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                text: page.selectedCount >= 8 ? qsTr("已达8路上限，请先取消一个通道再选择。") : qsTr("电压与电流可混合选择，最多8路同屏。")
                color: page.selectedCount >= 8 ? theme.warning : theme.textWeak
                font.pixelSize: theme.fontCaption; wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true; elide: Text.ElideRight
                    text: page.selectedCount ? qsTr("分析：%1").arg(page.chanName(wave.primaryChannel)) : qsTr("尚未选择通道")
                    color: theme.textSub; font.pixelSize: theme.fontCaption
                }
                TouchButton { text: qsTr("完成"); highlighted: true; icon.source: "qrc:/qml/icons/channels.svg"; onClicked: chanPopup.close() }
            }
        }
    }


    SplitView {
        anchors.fill: parent
        orientation: Qt.Horizontal
        // SplitView的实际分隔距离由handle宽度决定，不能只设置spacing。
        handle: Rectangle {
            implicitWidth: page.compact ? 0 : (theme.touch ? 20 : 12) * Math.min(1, page.panelExtent / 400)
            implicitHeight: 18
            color: theme.windowBg
            Rectangle {
                anchors.centerIn: parent
                width: 3
                height: 40
                radius: 1.5
                color: SplitHandle.hovered || SplitHandle.pressed ? theme.primary : theme.border
            }
        }

        // ===== 左侧：波形图（可拖宽；右侧面板可折叠让波形占满） =====
        Rectangle {
            SplitView.fillWidth: true
            SplitView.minimumWidth: 320
            color: theme.cardBg
            radius: 6
            border.color: theme.border

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: page.compact ? 8 : 14
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        IconButton {
                            symbol: "left"
                            text: qsTr("向左滚动工具栏")
                            visible: toolbarScroll.contentWidth > toolbarScroll.width
                            enabled: toolbarScroll.contentX > 0
                            onClicked: toolbarScroll.contentX = Math.max(0, toolbarScroll.contentX - toolbarScroll.width * 0.7)
                        }
                    Flickable {
                        id: toolbarScroll
                        objectName: "waveToolbar"
                        Layout.fillWidth: true
                        Layout.preferredHeight: theme.toolbarHeight
                        contentWidth: toolbarRow.implicitWidth
                        contentHeight: height
                        flickableDirection: Flickable.HorizontalFlick
                        boundsBehavior: Flickable.StopAtBounds
                        clip: true
                        ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AlwaysOn; minimumSize: 0.1 }
                        Row {
                        id: toolbarRow
                        spacing: 6
                        IconButton {
                            symbol: "channels"
                            badge: String(page.selectedCount)
                            text: qsTr("选择显示通道（%1/8）").arg(page.selectedCount)
                            ToolTip.visible: hovered || down
                            ToolTip.text: qsTr("选择显示通道（最多8路同屏叠加）；图例◆为主通道；点击图例隐藏或恢复曲线")
                            onClicked: chanPopup.open()
                        }
                        Rectangle { width: 1; height: theme.controlHeight; color: theme.borderLight }
                        // 波形工具栏（仿示波器/DAQ专业软件）
                        IconButton {
                            objectName: "freezeButton"
                            symbol: wave.frozen ? "play" : "pause"
                            text: wave.frozen ? qsTr("恢复滚动") : qsTr("冻结画面")
                            ToolTip.visible: hovered || down
                            ToolTip.text: wave.frozen ? qsTr("恢复滚动显示（示波器Run）") : qsTr("仅冻结画面，后台继续采集；停止采集请使用顶部停止按钮")
                            checkable: true
                            checked: wave.frozen
                            onClicked: wave.frozen = !wave.frozen
                        }
                        IconButton {
                            symbol: "zoom-in"
                            enabled: !wave.spectrumMode
                            text: qsTr("放大")
                            ToolTip.visible: hovered || down
                            ToolTip.text: qsTr("时间轴放大（Zoom In，光标在图内时以光标为中心）")
                            onClicked: wave.zoomIn()
                        }
                        IconButton {
                            symbol: "zoom-out"
                            enabled: !wave.spectrumMode
                            text: qsTr("缩小")
                            ToolTip.visible: hovered || down
                            ToolTip.text: qsTr("时间轴缩小（Zoom Out）")
                            onClicked: wave.zoomOut()
                        }
                        IconButton {
                            symbol: "autoscale"
                            enabled: !wave.spectrumMode && !wave.trendMode
                            text: qsTr("Y 自适应")
                            ToolTip.visible: hovered || down
                            ToolTip.text: qsTr("按可见窗口数据自动调整Y量程（Autoscale）")
                            onClicked: wave.autoScaleY()
                        }
                        IconButton {
                            symbol: "cursors"
                            enabled: !wave.spectrumMode && !wave.trendMode
                            text: wave.cursorsVisible ? qsTr("游标") : qsTr("游标")
                            ToolTip.visible: hovered || down
                            ToolTip.text: qsTr("垂直游标测量：拖拽A/B游标，读数Δt、频率、ΔV（Cursors）")
                            checkable: true
                            checked: wave.cursorsVisible
                            onClicked: wave.cursorsVisible = !wave.cursorsVisible
                        }
                        IconButton {
                            symbol: "reset"
                            text: qsTr("复位")
                            ToolTip.visible: hovered || down
                            ToolTip.text: qsTr("恢复自动跟随与Y默认，解除冻结（Reset）")
                            onClicked: wave.resetView()
                        }
                        IconButton {
                            symbol: "trigger"
                            checked: wave.triggerArmed
                            text: wave.triggerArmed ? qsTr("触发") : qsTr("触发")
                            ToolTip.visible: hovered || down
                            ToolTip.text: qsTr("软件触发：设定沿和电平，分析通道过阈时定格画面。")
                            onClicked: trigPopup.open()
                        }
                        Rectangle { width: 1; height: theme.controlHeight; color: theme.borderLight }
                        Label { text: qsTr("统计窗"); height: statsCombo.height; verticalAlignment: Text.AlignVCenter }
                        TouchComboBox {
                            id: statsCombo
                            model: ["0.2s", "1s", "5s", qsTr("可见窗口")]
                            currentIndex: 1
                            ToolTip.visible: hovered || down
                            ToolTip.text: qsTr("测量框的统计窗口：固定时长滑动窗（增量计算）或按可见窗口；开游标时统计游标区间")
                            onActivated: function(index) { wave.statsWindow = [0.2, 1, 5, 0][index] }
                        }
                        IconButton {
                            symbol: "spectrum"
                            text: wave.spectrumMode ? qsTr("频谱") : qsTr("频谱")
                            ToolTip.visible: hovered || down
                            ToolTip.text: qsTr("多通道频谱：可选汉宁窗或平顶窗，电压／电流分轴；点击图例隐藏或恢复")
                            checkable: true
                            checked: wave.spectrumMode
                            onClicked: wave.spectrumMode = !wave.spectrumMode
                        }
                        TouchComboBox {
                            objectName: "spectrumWindowSelector"
                            visible: wave.spectrumMode
                            model: [qsTr("汉宁窗"), qsTr("平顶窗")]
                            currentIndex: wave.spectrumWindow
                            onActivated: function(index) { wave.spectrumWindow=index }
                            ToolTip.visible: hovered || down
                            ToolTip.text: qsTr("Hanning：适合频率分辨；Flattop：适合幅值测量，频率分辨率较低")
                        }
                        IconButton {
                            symbol: "trend"
                            text: wave.trendMode ? qsTr("趋势") : qsTr("趋势")
                            enabled: statsCombo.currentIndex !== 3
                            ToolTip.visible: hovered || down
                            ToolTip.text: qsTr("按统计窗绘制分析通道的 Mean、RMS、Vpp 趋势；可见窗口模式下不可用。")
                            checkable: true
                            checked: wave.trendMode
                            onClicked: wave.trendMode = !wave.trendMode
                        }
                        Rectangle { width: 1; height: theme.controlHeight; color: theme.borderLight }
                        Label { visible: !wave.spectrumMode; text: qsTr("显示窗口(s)"); height: windowCombo.height; verticalAlignment: Text.AlignVCenter }
                        TouchComboBox {
                            visible: !wave.spectrumMode
                            id: windowCombo
                            model: ["5", "10", "30", "60"]
                            currentIndex: 2
                        }
                        IconButton {
                            visible: !wave.spectrumMode
                            objectName: "timeBaseButton"
                            symbol: ["clock", "relative-time", "sample-index"][wave.timeBase]
                            text: [qsTr("墙钟"), qsTr("T+相对"), qsTr("点数")][wave.timeBase]
                            ToolTip.visible: hovered || down
                            ToolTip.text: [qsTr("X轴当前：绝对墙钟时间。点击切换为相对时间（采集启动=T+0）"),
                                           qsTr("X轴当前：相对时间（采集启动=T+0）。点击切换为样本点数（与CSV Index同口径）"),
                                           qsTr("X轴当前：样本点数（全局样本序号）。点击切换回绝对墙钟时间")][wave.timeBase]
                            onClicked: wave.timeBase = (wave.timeBase + 1) % 3
                        }
                    }
                    }

                        IconButton {
                            symbol: "right"
                            text: qsTr("向右滚动工具栏")
                            visible: toolbarScroll.contentWidth > toolbarScroll.width
                            enabled: toolbarScroll.contentX < toolbarScroll.contentWidth - toolbarScroll.width - 1
                            onClicked: toolbarScroll.contentX = Math.min(toolbarScroll.contentWidth - toolbarScroll.width, toolbarScroll.contentX + toolbarScroll.width * 0.7)
                        }
                    }

                    WaveformView {
                        id: wave
                        objectName: "waveform"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        range: page.yRange
                        windowSeconds: parseFloat(windowCombo.model[windowCombo.currentIndex])
                    }


                }
            }

            // ===== 右侧：设置面板（按config.ini字段，可折叠） =====
            Rectangle {
                id: rightPanel
                objectName: "settingsPanel"
                clip: true
                SplitView.preferredWidth: Math.min(420, page.panelExtent)
                SplitView.minimumWidth: page.panelCollapsed ? 0 : Math.min(400, page.panelExtent)
                SplitView.maximumWidth: page.panelExtent
                visible: !page.compact && page.panelExtent > 0.5
                color: theme.cardAlt
                radius: 6

                Flickable {
                    anchors.fill: parent
                    id: configScroll
                    objectName: "configScroll"
                    parent: page.compact ? settingsDrawer.contentItem : rightPanel
                    anchors.topMargin: page.compact ? theme.controlHeight + 8 : 0
                    contentWidth: width
                    contentHeight: configCol.implicitHeight + 40
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar { }
                ColumnLayout {
                    id: configCol
                    x: 20
                    y: 20
                    width: configScroll.width - 52
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: qsTr("基本采样配置"); font.bold: true; font.pixelSize: theme.fontTitle }
                        Item { Layout.fillWidth: true }
                        TouchButton {
                            objectName: "samplingLockBadge"
                            visible: !page.idle
                            text: qsTr("已锁定"); icon.source: "qrc:/qml/icons/lock.svg"
                            flat: true
                            onClicked: lockNotice.open()
                            ToolTip.visible: hovered || activeFocus
                            ToolTip.text: qsTr("采集期间无法修改采样参数，请先停止采集。")
                            Popup {
                                id: lockNotice
                                y: parent.height; x: parent.width-width
                                width: Math.min(300,page.width-40); padding: 12
                                background: Rectangle { color: theme.cardBg; border.color: theme.border; radius: theme.radius }
                                contentItem: Label { text: qsTr("采集期间无法修改采样参数，请先停止采集。"); wrapMode: Text.Wrap; color: theme.textMain }
                            }
                        }
                    }
                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 8
                        rowSpacing: 8

                        Label { text: qsTr("设备别名") }
                        TouchTextField {
                            id: aliasField
                            objectName: "aliasField"
                            Layout.fillWidth: true
                            text: ctrl.initialAlias
                            placeholderText: qsTr("默认DDADev0")
                            enabled: page.idle
                        }
                        Label { text: qsTr("采样率 (S/s)") }
                        TouchComboBox {
                            id: sampleCombo
                            Layout.fillWidth: true
                            model: page.sampleRates
                            currentIndex: Math.max(0, page.sampleRates.indexOf(ctrl.initialSampleRate))
                            enabled: page.idle
                        }
                        Label { text: qsTr("量程 (V)") }
                        TouchComboBox {
                            id: rangeCombo
                            Layout.fillWidth: true
                            model: ["±0.5", "±1", "±5", "±10"]
                            currentIndex: ctrl.initialRangeIndex
                            enabled: page.idle
                        }
                        Label { text: qsTr("采集时长 (s，0=持续)") }
                        TouchSpinBox {
                            id: durationSpin
                            Layout.fillWidth: true
                            from: 0
                            to: 86400
                            value: ctrl.initialDuration
                            editable: true
                            enabled: page.idle
                        }
                    }

                    Label {
                        text: qsTr("高级配置")
                        font.bold: true
                        font.pixelSize: theme.fontTitle
                    }
                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 8
                        rowSpacing: 8

                        Label { text: qsTr("每块点数") }
                        TouchSpinBox {
                            id: blockSpin
                            objectName: "blockSpin"
                            Layout.fillWidth: true
                            from: 1
                            to: 200000
                            value: ctrl.initialBlockSize
                            editable: true
                            enabled: page.idle
                        }
                        Label { text: qsTr("DI轮询间隔 (ms)") }
                        TouchSpinBox {
                            id: pollSpin
                            Layout.fillWidth: true
                            from: 1
                            to: 60000
                            value: ctrl.initialPoll
                            editable: true
                            enabled: page.idle
                        }
                        Label { text: qsTr("文件存储") }
                        TouchCheckBox {
                            id: csvCheck
                            Layout.fillWidth: true
                            text: qsTr("文件存储（每5秒滚动）")
                            enabled: page.idle
                        }
                        Label { text: qsTr("记录格式") }
                        TouchComboBox {
                            Layout.fillWidth: true
                            model: [qsTr("CSV（通用）"), qsTr("BIN（float32，体积1/4）"), qsTr("CSV+BIN 双写")]
                            enabled: page.idle && csvCheck.checked
                            currentIndex: ctrl.recordFormat
                            onActivated: function(index) { ctrl.recordFormat = index }
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("BIN=float32二进制流（含文件头），适合长时间高速记录；CSV通用可交换")
                        }
                        Label { text: qsTr("模拟数据") }
                        TouchCheckBox {
                            id: simCheck
                            Layout.fillWidth: true
                            text: qsTr("无板卡演示（内置信号）")
                            // 初值默认false；不用 `checked: false` 绑定写法——UIA/C++侧置true不会打断QML绑定，会被弹回
                            enabled: page.idle
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("无需板卡，模拟全部32路50Hz交流信号；电流以mA显示。")
                        }
                    }

                    Item { Layout.fillHeight: true }

                    Flow {
                        Layout.fillWidth: true
                        Layout.preferredHeight: implicitHeight
                        spacing: 6

                        ActionButton {
                            objectName: "saveConfigAction"
                            symbol: "save"
                            text: qsTr("保存")
                            description: qsTr("保存配置")
                            enabled: page.idle
                            onClicked: {
                                const ok = ctrl.saveConfig(aliasField.text, page.sampleRates[sampleCombo.currentIndex],
                                                       rangeCombo.currentIndex, durationSpin.value,
                                                       blockSpin.value, pollSpin.value)
                                page.notify(ok ? qsTr("配置已保存") : ctrl.configError, ok ? "success" : "error")
                            }
                        }
                        ActionButton {
                            objectName: "exportCsvAction"
                            symbol: "export"
                            text: page.exporting ? qsTr("正在导出…") : qsTr("导出CSV")
                            description: qsTr("导出波形 CSV")
                            enabled: page.hasData && page.selectedCount > 0 && !page.exporting
                            onClicked: exportDialog.open()
                        }
                        ActionButton {
                            objectName: "replayCsvAction"
                            symbol: "play"
                            text: qsTr("回放")
                            description: qsTr("加载导出的CSV，按原采样率重放（波形/统计/趋势全链路复现）")
                            enabled: page.idle
                            onClicked: replayDialog.open()
                        }
                        ActionButton {
                            objectName: "exportImageAction"
                            symbol: "image"
                            text: qsTr("截图")
                            description: qsTr("波形+测量框合成PNG（报告用）")
                            enabled: page.hasData
                            onClicked: imageDialog.open()
                        }
                    }
                }
            }
        }

    }
    TouchButton {
        id: panelToggle
        objectName: "panelToggle"
        visible: !page.compact
        z: 5
        width: theme.controlWidth
        height: theme.touch ? 72 : 56
        x: rightPanel.visible ? Math.max(0, rightPanel.x - width) : page.width - width
        y: Math.max(0, (page.height - height) / 2)
        padding: 0
        text: page.panelCollapsed ? qsTr("展开采集设置") : qsTr("折叠采集设置")
        Accessible.name: text
        scale: 1
        background: Item { }
        contentItem: Item {
            Rectangle {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: theme.touch ? 20 : 12
                height: theme.touch ? 64 : 44
                radius: width / 2
                color: panelToggle.down ? theme.border : panelToggle.hovered || panelToggle.activeFocus ? theme.cardAlt : theme.windowBg
                border.color: panelToggle.activeFocus ? theme.primary : "transparent"
                Behavior on color { ColorAnimation { duration: theme.motionFast } }
                Text {
                    anchors.centerIn: parent
                    text: page.panelCollapsed ? "‹" : "›"
                    font.family: "Segoe UI"
                    font.pixelSize: theme.touch ? 26 : 20
                    color: panelToggle.hovered || panelToggle.activeFocus ? theme.primary : theme.textWeak
                }
            }
        }
        ToolTip.visible: hovered || activeFocus
        ToolTip.text: text
        ToolTip.delay: 600
        onClicked: page.openSettings()
    }

}

