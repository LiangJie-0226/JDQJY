import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import ".."
import "../components"

/** 通道校准页（产品化）：表格布局（通道/类型/实时原始值/k/b/操作）+ 两点校准向导。
 *  修改实时生效；保存 calibration.ini；复位经 calibrationChanged 信号回填。 */
Item {
    id: page
    property Theme theme: Theme { }
    property Item view                      // Main.qml 传入的 WaveformView
    objectName: "calibrationPage"
    property int channelGroup: 0
    property bool statusError: false
    property int calCh: 0            // 两点校准当前通道（页级作用域，避免Popup id实例属性跨作用域解析）
    property string statusText: ""

    function channelLabel(ch) { const language = ctrl.language; return view ? view.channelName(ch) : "" }
    function refreshAll() {
        if (!view) return
        for (let i = 0; i < 32; ++i) {
            const it = rowRep.itemAt(i)
            if (it) { it.kText = view.calibrationK(i); it.bText = view.calibrationB(i) }
        }
    }
    Component.onCompleted: refreshAll()
    Connections {
        target: view
        function onCalibrationChanged() { page.refreshAll() }
    }
    // 采集中刷新实时原始值列（校准辅助读数）
    Timer {
        interval: 500
        running: ctrl.state === "collecting"
        repeat: true
        onTriggered: {
            if (!view) return
            for (let i = 0; i < 32; ++i) {
                const it = rowRep.itemAt(i)
                if (it) { const value = view.lastRaw(i); it.rawText = isFinite(value) ? value.toFixed(4) + " V" : "—" }
            }
        }
    }

    // ===== 行组件 =====
    component CalRow: Rectangle {
        id: row
        objectName: "calibrationRow" + ch
        property int ch: 0
        property alias kText: kField.text
        property alias bText: bField.text
        property alias rawText: rawLabel.text
        readonly property bool isCurrent: ch >= 16
        visible: page.channelGroup === 0 || (page.channelGroup === 1 ? ch < 16 : ch >= 16)
        height: theme.rowHeight
        color: ch % 2 === 0 ? theme.cardBg : theme.cardAlt

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 8
            spacing: 8

            // 类型色条 + 通道名
            Rectangle {
                Layout.preferredWidth: 4
                Layout.fillHeight: true
                Layout.margins: 4
                radius: 2
                color: row.isCurrent ? theme.currentColor : theme.voltageColor
            }
            Label {
                Layout.preferredWidth: page.width < 1000 ? 100 : 160
                text: view ? page.channelLabel(ch) : ""
                font.pixelSize: theme.fontBody
                color: theme.textMain
                elide: Text.ElideMiddle
            }
            Label {
                Layout.preferredWidth: 36
                text: row.isCurrent ? qsTr("电流") : qsTr("电压")
                font.pixelSize: theme.fontCaption
                color: row.isCurrent ? theme.currentColor : theme.voltageColor
            }
            Label {
                id: rawLabel
                Layout.preferredWidth: 84
                text: "—"
                font.pixelSize: theme.fontBody
                font.family: "Consolas"
                color: theme.textSub
            }
            TouchTextField { numericInput: true;
                id: kField
                Layout.preferredWidth: page.width < 1000 ? 88 : 120
                placeholderText: "1"
                font.pixelSize: theme.fontBody
                selectByMouse: true
                validator: DoubleValidator { decimals: 6; bottom: 0.000001; notation: DoubleValidator.StandardNotation }
                ToolTip.visible: hovered
                ToolTip.text: qsTr("增益/变比 k（显示值 = k×原始 + b）")
                onEditingFinished: if (view && acceptableInput && bField.acceptableInput) view.setCalibration(ch, Number(text), Number(bField.text))
            }
            Label { text: "+"; color: theme.textWeak }
            TouchTextField { numericInput: true;
                id: bField
                Layout.preferredWidth: page.width < 1000 ? 88 : 120
                placeholderText: "0"
                font.pixelSize: theme.fontBody
                selectByMouse: true
                validator: DoubleValidator { decimals: 6; notation: DoubleValidator.StandardNotation }
                ToolTip.visible: hovered
                ToolTip.text: qsTr("零漂/偏置 b")
                onEditingFinished: if (view && acceptableInput && kField.acceptableInput) view.setCalibration(ch, Number(kField.text), Number(text))
            }
            Item { Layout.fillWidth: true }
            IconButton {
                symbol: "calibrate"
                text: qsTr("两点校准")
                font.pixelSize: theme.fontCaption
                enabled: ctrl.state === "collecting"
                ToolTip.visible: hovered
                ToolTip.text: qsTr("向导式：接标准源，取两个点的标准值与当前读数，自动算 k/b（需采集中）")
                onClicked: { page.calCh = ch; std1.text = read1.text = std2.text = read2.text = ""; calDialog.open() }
            }
            IconButton {
                symbol: "reset"
                text: qsTr("复位")
                ToolTip.visible: hovered
                ToolTip.text: qsTr("该路复位为 k=1, b=0")
                onClicked: if (view) view.resetCalibration(ch)
            }
        }
    }

    // ===== 两点校准向导（Popup 非模态：校准时可同时观察波形） =====
    Popup {
        enter: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 160; easing.type: Easing.OutCubic }
            NumberAnimation { property: "scale"; from: 0.98; to: 1; duration: 160; easing.type: Easing.OutCubic }
        }
        exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 100 } }
        id: calDialog
        objectName: "twoPointCalibrationPopup"
        modal: false
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        width: Math.min(560, page.width - 24)
        height: Math.min(calContent.implicitHeight + padding * 2, page.height - 16)
        anchors.centerIn: parent // 挂在页面项上（不用Overlay——其上的控件辅助交互/焦点链异常）
        padding: 14
        background: Rectangle {
            radius: theme.radius
            color: theme.cardBg
            border.color: theme.border

        }

        ScrollView {
            id: calScroll
            anchors.fill: parent
            contentWidth: availableWidth
        ColumnLayout {
            id: calContent
            width: calScroll.availableWidth
            spacing: 10

            Label {
                text: qsTr("两点校准 — ") + (view ? page.channelLabel(page.calCh) : "")
                font.bold: true
                font.pixelSize: theme.fontTitle
                color: theme.textMain
            }
            Label {
                text: qsTr("接标准信号源，先后取低点/高点：读数可手动填或“取当前”。\nk=(标准₂−标准₁)/(读数₂−读数₁)，b=标准₁−k×读数₁")
                color: theme.textSub
                font.pixelSize: theme.fontCaption
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
            }
            GridLayout {
                Layout.fillWidth: true
                columns: 3
                columnSpacing: 12
                rowSpacing: 10
                Item { Layout.preferredWidth: 76 }
                Label { text: qsTr("低点"); color: theme.primary; font.bold: true }
                Label { text: qsTr("高点"); color: theme.primary; font.bold: true }
                Label { text: qsTr("标准值"); color: theme.textSub }
                RowLayout {
                    Layout.fillWidth: true
                    TouchTextField { id: std1; objectName: "calStandardLow"; numericInput: true; Layout.fillWidth: true; Layout.minimumWidth: 40; selectByMouse: true }
                    Label { text: page.calCh >= 16 ? "mA" : "V"; color: theme.textWeak }
                }
                RowLayout {
                    Layout.fillWidth: true
                    TouchTextField { id: std2; objectName: "calStandardHigh"; numericInput: true; Layout.fillWidth: true; Layout.minimumWidth: 40; selectByMouse: true }
                    Label { text: page.calCh >= 16 ? "mA" : "V"; color: theme.textWeak }
                }
                Label { text: qsTr("原始读数"); color: theme.textSub }
                RowLayout {
                    Layout.fillWidth: true
                    TouchTextField { id: read1; objectName: "calRawLow"; numericInput: true; Layout.fillWidth: true; Layout.minimumWidth: 40; selectByMouse: true }
                    Label { text: "V"; color: theme.textWeak }
                    IconButton { symbol: "calibrate"; text: qsTr("取当前"); enabled: ctrl.state === "collecting"; onClicked: if(view) read1.text=view.lastRaw(page.calCh).toFixed(4) }
                }
                RowLayout {
                    Layout.fillWidth: true
                    TouchTextField { id: read2; objectName: "calRawHigh"; numericInput: true; Layout.fillWidth: true; Layout.minimumWidth: 40; selectByMouse: true }
                    Label { text: "V"; color: theme.textWeak }
                    IconButton { symbol: "calibrate"; text: qsTr("取当前"); enabled: ctrl.state === "collecting"; onClicked: if(view) read2.text=view.lastRaw(page.calCh).toFixed(4) }
                }
            }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: theme.borderLight }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                TouchButton {
                    objectName: "applyTwoPointCalibration"
                    icon.source: "qrc:/qml/icons/check.svg"
                    text: qsTr("应用校准")
                    highlighted: true
                    enabled: view && [read1.text, read2.text, std1.text, std2.text].every(function(t) { return t.trim().length > 0 && isFinite(Number(t)) })
                        && Number(read1.text) !== Number(read2.text)
                        && (Number(std2.text) - Number(std1.text)) / (Number(read2.text) - Number(read1.text)) > 0
                        && isFinite((Number(std2.text) - Number(std1.text)) / (Number(read2.text) - Number(read1.text)))
                        && isFinite(Number(std1.text) - ((Number(std2.text) - Number(std1.text)) / (Number(read2.text) - Number(read1.text))) * Number(read1.text))
                    onClicked: {
                        const r1 = Number(read1.text), r2 = Number(read2.text)
                        const factor = page.calCh >= 16 ? 1000 : 1
                        const s1 = Number(std1.text)/factor, s2 = Number(std2.text)/factor
                        const k = (s2 - s1) / (r2 - r1)
                        const b = s1 - k * r1
                        view.setCalibration(page.calCh, k, b)
                        page.statusError = false
                        page.statusText = page.channelLabel(page.calCh) + qsTr(" 两点校准：k=") + k.toFixed(6) + " b=" + b.toFixed(6)
                        calDialog.close()
                    }
                }
                Label {
                    visible: read1.text.length > 0 && read2.text.length > 0 && parseFloat(read1.text) === parseFloat(read2.text)
                    text: qsTr("两点读数相同，无法计算")
                    color: theme.error
                    font.pixelSize: theme.fontCaption
                }
                Item { Layout.fillWidth: true }
                TouchButton { text: qsTr("关闭"); flat: true; onClicked: calDialog.close() }
            }
        }
        }
    }

    Dialog {
        id: resetDialog
        objectName: "resetDialog"
        implicitWidth: 460
        width: Math.min(implicitWidth, page.width - 24)
        anchors.centerIn: parent
        modal: true
        title: qsTr("重置全部通道校准？")
        focus: true
        closePolicy: Popup.CloseOnEscape
        onOpened: cancelReset.forceActiveFocus()
        contentItem: Label {
            wrapMode: Text.Wrap
            text: qsTr("将全部32个通道恢复为默认值：增益 k = 1，偏置 b = 0。\n此操作会覆盖当前校准参数，需保存后持久生效。")
            color: theme.textMain; font.pixelSize: theme.fontBody
        }
        footer: Rectangle {
            color: theme.cardBg
            implicitHeight: theme.controlHeight+24
            RowLayout {
                anchors.fill: parent; anchors.margins: 12; spacing: 8
                Item { Layout.fillWidth: true }
                TouchButton { id: cancelReset; text: qsTr("取消"); onClicked: resetDialog.reject() }
                TouchButton {
                    objectName: "confirmCalibrationReset"
                    text: qsTr("重置全部"); icon.source: "qrc:/qml/icons/reset.svg"
                    palette.buttonText: theme.error
                    onClicked: { if(view) view.resetCalibration(-1); resetDialog.close() }
                }
            }
        }
        background: Rectangle { color: theme.cardBg; border.color: theme.border; radius: theme.radius }
    }
    // ===== 页面布局 =====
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

        RowLayout {
            Layout.fillWidth: true
            spacing: theme.spaceM
            Label {
                text: page.width < 1100 ? qsTr("通道校准") : qsTr("通道校准（线性校准：显示值 y = k·x + b）")
                font.bold: true
                font.pixelSize: theme.fontTitle
                color: theme.textMain
            }
            Item { Layout.fillWidth: true }
            TouchComboBox {
                objectName: "calibrationGroup"
                model: [qsTr("全部通道"), qsTr("电压通道"), qsTr("电流通道")]
                onActivated: function(index) { page.channelGroup = index }
            }
            IconButton {
                symbol: "reset"
                text: qsTr("全部复位")
                onClicked: resetDialog.open()
            }
            TouchButton {
                text: qsTr("保存")
                highlighted: true
                onClicked: if (view) { page.statusError = !view.saveCalibration(); page.statusText = page.statusError ? qsTr("保存失败，请检查目录写入权限") : qsTr("校准参数已保存") }
            }
        }

        Label {
            Layout.fillWidth: true
            visible: page.statusText.length > 0
            text: page.statusText
            color: page.statusError ? theme.error : theme.running
            wrapMode: Text.Wrap
            font.pixelSize: theme.fontCaption
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 180
            color: theme.cardBg
            radius: theme.radius
            border.color: theme.border

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 1
                spacing: 0

                // 表头
                Rectangle {
                    Layout.fillWidth: true
                    height: theme.touch ? 40 : 32
                    radius: theme.radius
                    color: theme.tableHead
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        spacing: 8
                        Item { Layout.preferredWidth: 4 }
                        Label { Layout.preferredWidth: page.width < 1000 ? 100 : 160; text: qsTr("通道"); font.bold: true; font.pixelSize: theme.fontCaption; color: theme.textSub }
                        Label { Layout.preferredWidth: 36; text: qsTr("类型"); font.bold: true; font.pixelSize: theme.fontCaption; color: theme.textSub }
                        Label { Layout.preferredWidth: 84; text: qsTr("实时原始值"); font.bold: true; font.pixelSize: theme.fontCaption; color: theme.textSub }
                        Label { Layout.preferredWidth: page.width < 1000 ? 200 : 264; text: qsTr("增益 k  +  零漂 b"); font.bold: true; font.pixelSize: theme.fontCaption; color: theme.textSub }
                        Item { Layout.fillWidth: true }
                        Label { Layout.preferredWidth: theme.controlWidth * 2 + 8; text: qsTr("操作"); font.bold: true; font.pixelSize: theme.fontCaption; color: theme.textSub }
                    }
                }
                Rectangle { Layout.fillWidth: true; height: 1; color: theme.borderLight }

                Flickable {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentHeight: rowCol.implicitHeight + 8
                    contentWidth: width
                    ScrollBar.horizontal: ScrollBar { }
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar { }

                    ColumnLayout {
                        id: rowCol
                        width: parent.width
                        spacing: 0
                        Repeater {
                            id: rowRep
                            model: 32
                            delegate: CalRow { ch: index; Layout.fillWidth: true }
                        }
                    }
                }
            }
        }

        Label {
            text: qsTr("k=增益/变比（钳表1V=10A填10），b=零漂/偏置；修改实时生效于波形、测量、功率与导出；保存后下次启动自动加载。“两点校准”需在采集中使用。")
            color: theme.textWeak
            font.pixelSize: theme.fontCaption
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
        }
    }
    }
}

