// 作者 Liangjie，2026-11-26。按轮次与指标类别展示已接收的测量记录。
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "common"

Rectangle {
    id: page
    property bool touchMode: false
    property string heading: "测量详情"
    property string dutSerial: ""
    property string liveText: ""
    property string finishedText: ""
    property string finishedTone: "neutral"
    property bool followLatest: false
    property bool loadingReport: false
    property bool reportsAvailable: false
    property string scanParameters: ""
    property string currentVoltage: ""
    property string errorText: ""
    property string emptyText: "暂无测量记录"
    property var rounds: []
    property var roundModel: null
    property bool showRoundNumbers: false
    property int completedRounds: 0
    property bool hasMeasurements: false
    property int plannedRounds: 1
    property bool showEmptyMessage: false
    signal closeRequested()
    signal reportsRequested()
    UiMetrics { id: metrics; touch: page.touchMode }
    color: metrics.surface

    property int selectedRound: 0
    property int roundRevision: 0
    readonly property int availableRounds: {
        const revision = roundRevision
        return roundModel ? roundModel.rowCount() : rounds.length
    }
    readonly property int displayedRound: followLatest ? availableRounds - 1
                                                        : Math.min(selectedRound, availableRounds - 1)

    Connections {
        target: page.roundModel
        function onRowsInserted() {
            ++page.roundRevision
            if (page.followLatest)
                Qt.callLater(page.showLatestRound)
        }
        function onRowsRemoved() { ++page.roundRevision }
        function onModelReset() {
            ++page.roundRevision
            if (page.followLatest)
                Qt.callLater(page.showLatestRound)
        }
        function onDataChanged() { ++page.roundRevision }
    }

    onRoundsChanged: if (followLatest) Qt.callLater(page.showLatestRound)
    onFollowLatestChanged: if (followLatest) Qt.callLater(page.showLatestRound)

    function selectRound(row) {
        followLatest = false
        selectedRound = Math.max(0, Math.min(row, availableRounds - 1))
        listing.positionViewAtIndex(selectedRound, ListView.Beginning)
    }

    function showLatestRound() {
        if (!followLatest)
            return
        listing.forceLayout()
        if (listing.count > 0)
            listing.positionViewAtIndex(listing.count - 1, ListView.Beginning)
    }

    function compactStepHeight() {
        if (showRoundNumbers || rounds.length !== 1)
            return 0
        const sections = groups(rounds[0].records)
        if (!sections.length || !sections.every(section => section.title.includes("电压")))
            return 0
        listing.forceLayout()
        if (listing.contentHeight <= 0)
            return 0
        return Math.ceil(identity.implicitHeight + listing.contentHeight + actions.implicitHeight
            + 4 * metrics.gap + (notice.visible ? notice.implicitHeight + metrics.gap : 0))
    }

    function groups(records) {
        const sections = [
            {title: "线圈", rows: []},
            {title: "接触电阻", rows: []},
            {title: "吸合时序", rows: []},
            {title: "释放时序", rows: []},
            {title: "电压", rows: []},
            {title: "其他指标", rows: []}
        ]
        // C++ 传入的是 QVariantList，按索引读取以兼容 QML 序列。
        for (let i = 0; i < records.length; ++i) {
            const record = records[i]
            const name = record.label || ""
            const index = name.includes("电压") ? 4
                        : name.startsWith("线圈") ? 0
                        : name.includes("电阻") ? 1
                        : name.startsWith("吸合") ? 2
                        : name.startsWith("释放") ? 3 : 5
            if ((index === 2 || index === 3) && record.channel === "ALL")
                continue
            sections[index].rows.push(record)
        }
        const result = []
        for (let i = 0; i < sections.length; ++i) {
            const section = sections[i]
            if (section.title === "电压") {
                const voltageSections = []
                for (let j = 0; j < section.rows.length; ++j) {
                    const record = section.rows[j]
                    let voltage = voltageSections.find(group => group.title === record.label)
                    if (!voltage) {
                        voltage = {title: record.label, rows: [], itemBit: record.itemBit}
                        voltageSections.push(voltage)
                    }
                    voltage.rows.push(record)
                }
                voltageSections.sort((a, b) => a.itemBit - b.itemBit)
                result.push(...voltageSections)
            } else if (section.rows.length) {
                result.push(section)
            }
        }
        return result
    }

    function matrix(section) {
        const contact = section.title === "接触电阻"
        const timing = section.title.endsWith("时序")
        if (!contact && !timing)
            return null

        const items = section.rows.map(record => {
            const channel = record.channel || ""
            return {
                key: contact ? channel.slice(0, 2) : record.label,
                column: contact ? "G" + channel.slice(2) : channel,
                record: record
            }
        })
        if (items.some(item => !/^G[1-9][0-9]*$/.test(item.column)
                               || (contact && !["NC", "NO"].includes(item.key))))
            return null

        const columns = [...new Set(items.map(item => item.column))]
        columns.sort((a, b) => Number(a.slice(1)) - Number(b.slice(1)))
        const names = contact ? ["NC", "NO"] : [...new Set(items.map(item => item.key))]
        if (timing)
            names.sort((a, b) => timingOrder(a) - timingOrder(b))
        const cells = []
        for (let i = 0; i < names.length; ++i) {
            const name = names[i]
            cells.push(name)
            const ranges = new Map()
            for (let j = 0; j < columns.length; ++j) {
                const column = columns[j]
                const match = items.find(item => item.key === name && item.column === column)
                cells.push(match ? match.record : null)
                const range = match?.record.rule || "—"
                if (!ranges.has(range))
                    ranges.set(range, [])
                ranges.get(range).push(column)
            }
            cells.push(ranges.size === 1 ? ranges.keys().next().value
                : Array.from(ranges, ([range, groups]) => groups.join("/") + "：" + range).join("\n"))
        }
        return {columns, cells}
    }

    function timingOrder(name) {
        return name.includes("回跳") ? 2 : name.includes("断开") ? 1 : 0
    }

    function displayVoltage(rows, includeUnit = true) {
        const display = value => includeUnit ? (value || "—") : (value || "—").replace(/ V$/g, "")
        const lower = rows.find(record => record.channel === "LO")
        const upper = rows.find(record => record.channel === "HI")
        if (lower || upper)
            return display(lower?.value) + " ～ " + display(upper?.value)
        return display(rows[0]?.value)
    }

    function voltageLimit(rows) {
        return rows.find(record => record.rule && record.rule !== "—")?.rule || "—"
    }

    function voltageColor(rows) {
        if (rows.some(record => record.outcome === "不通过"))
            return metrics.error
        return rows.length > 0 && rows.every(record => record.outcome === "通过")
            ? metrics.success : metrics.text
    }

    component TableCell: Label {
        id: tableCell
        property bool headerCell: false
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.minimumHeight: Math.round(metrics.tableRowHeight * 0.85)
        color: headerCell ? metrics.secondaryText : metrics.text
        font.pixelSize: metrics.captionSize
        font.bold: headerCell
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        leftPadding: 6
        rightPadding: 6
        topPadding: 4
        bottomPadding: 4
        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
        background: Rectangle {
            color: tableCell.headerCell ? metrics.card : metrics.surface
            border.color: metrics.border
            border.width: 1
        }
    }

    component MetricCell: TableCell {
        property var record: null
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        text: record ? record.value : "—"
        Accessible.name: record ? [record.label, record.channel, record.value, record.outcome].filter(Boolean).join(" ")
                                : text
        color: !record ? metrics.secondaryText : record.outcome === "不通过" ? metrics.error
                       : record.outcome === "通过" ? metrics.success : metrics.text
        font.pixelSize: metrics.captionSize
        ToolTip.visible: hover.hovered && ToolTip.text.length > 0
        ToolTip.text: record ? [record.rule, record.formula, record.fault].filter(Boolean).join("\n") : ""
        HoverHandler { id: hover }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: metrics.gap
        spacing: metrics.gap
        IndustrialPanel {
            id: identity
            Layout.fillWidth: true
            touchMode: page.touchMode
            RowLayout {
                Layout.fillWidth: true
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    spacing: 2
                    Label {
                        Layout.fillWidth: true
                        text: page.heading
                        color: metrics.text
                        font.pixelSize: metrics.titleSize
                        font.bold: true
                        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: page.dutSerial.length > 0
                        text: qsTr("DUT %1").arg(page.dutSerial)
                        color: metrics.secondaryText
                        font.pixelSize: metrics.captionSize
                        elide: Text.ElideRight
                    }
                }
                ResultBadge {
                    Layout.alignment: Qt.AlignTop
                    visible: text.length > 0
                    touchMode: page.touchMode
                    text: page.liveText || page.finishedText
                    tone: page.liveText ? (page.liveText === qsTr("故障告警") ? "fail" : "active")
                                        : page.finishedTone
                }
            }
        }
        IndustrialPanel {
            visible: page.showRoundNumbers
            Layout.fillWidth: true
            touchMode: page.touchMode
            GridLayout {
                Layout.fillWidth: true
                columns: width >= (page.touchMode ? 800 : 650) ? 3 : 2
                columnSpacing: metrics.controlSpacing
                rowSpacing: metrics.controlSpacing
                Label {
                    text: qsTr("总进度  %1 / %2 轮").arg(page.completedRounds).arg(page.plannedRounds)
                    color: metrics.text
                    font.bold: true
                }
                ProgressBar {
                    id: roundProgress
                    Layout.fillWidth: true
                    Layout.minimumWidth: 72
                    from: 0
                    to: Math.max(1, page.plannedRounds)
                    value: Math.max(0, Math.min(to, page.completedRounds))
                    Accessible.name: qsTr("老化轮次进度")
                    padding: 0
                    background: Rectangle {
                        implicitHeight: 5
                        radius: height / 2
                        color: metrics.border
                    }
                    contentItem: Item {
                        implicitHeight: 5
                        Rectangle {
                            width: parent.width * roundProgress.visualPosition
                            height: parent.height
                            radius: height / 2
                            color: metrics.accent
                        }
                    }
                }
                Flow {
                    Layout.columnSpan: parent.columns === 2 ? 2 : 1
                    Layout.minimumWidth: 0
                    Layout.fillWidth: parent.columns === 2
                    visible: page.availableRounds > 0
                    spacing: metrics.controlSpacing
                    IndustrialButton {
                        touchMode: page.touchMode
                        text: "上一轮"
                        icon.source: "data:image/svg+xml," + encodeURIComponent(
                            '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="black" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><path d="M20 12H5m6-6-6 6 6 6"/></svg>')
                        enabled: page.displayedRound > 0
                        onClicked: page.selectRound(page.displayedRound - 1)
                    }
                    IndustrialComboBox {
                        touchMode: page.touchMode
                        height: metrics.controlHeight
                        width: page.touchMode ? 124 : 104
                        model: page.roundModel || page.rounds.map((entry, index) => ({
                            label: entry.label || qsTr("第%1轮").arg(entry.cycle ?? index + 1)
                        }))
                        textRole: "label"
                        currentIndex: page.displayedRound
                        Accessible.name: "选择测量轮次"
                        onActivated: index => page.selectRound(index)
                    }
                    IndustrialButton {
                        touchMode: page.touchMode
                        text: "下一轮"
                        icon.source: "../icons/home-arrow.svg"
                        enabled: page.displayedRound + 1 < page.availableRounds
                        onClicked: page.selectRound(page.displayedRound + 1)
                    }
                    IndustrialCheckBox {
                        touchMode: page.touchMode
                        text: "跟随最新"
                        checked: page.followLatest
                        onToggled: {
                            if (checked) {
                                page.followLatest = true
                            } else {
                                page.selectRound(page.displayedRound)
                            }
                        }
                    }
                }
            }
        }
        Label {
            id: notice
            visible: page.errorText.length > 0 || page.showEmptyMessage || !page.hasMeasurements
            text: page.errorText || (page.loadingReport ? "正在读取测量明细…"
                  : page.liveText ? "等待测量结果上报" : page.emptyText)
            Layout.fillWidth: true
            color: page.errorText ? metrics.error : metrics.secondaryText
            wrapMode: Text.Wrap
        }
        ListView {
            id: listing
            objectName: "metricRoundList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: metrics.gap
            model: page.roundModel || page.rounds.length
            onMovementStarted: {
                if (page.showRoundNumbers && page.followLatest) {
                    page.selectedRound = page.displayedRound
                    page.followLatest = false
                }
            }
            onMovementEnded: {
                if (!page.showRoundNumbers)
                    return
                const row = indexAt(1, contentY + 1)
                if (row >= 0)
                    page.selectedRound = row
            }
            ScrollBar.vertical: ScrollBar {}
            delegate: Frame {
                id: round
                required property int index
                required property var model
                readonly property var roundData: (page.roundModel ? model.roundEntry : page.rounds[index]) || ({records: []})
                readonly property var metricGroups: page.groups(roundData.records)
                readonly property bool voltageOnly: metricGroups.length > 0
                    && metricGroups.every(group => group.title.includes("电压"))
                readonly property bool wideVoltage: voltageOnly && availableWidth >= 680
                readonly property bool latest: page.liveText.length > 0 && index === listing.count - 1
                width: listing.width
                padding: metrics.gap
                background: Rectangle {
                    radius: 8
                    color: round.voltageOnly ? "transparent" : metrics.card
                    border.color: round.voltageOnly ? "transparent" : round.latest ? metrics.accent : metrics.border
                }
                contentItem: ColumnLayout {
                    spacing: metrics.gap
                    Label {
                        visible: page.showRoundNumbers
                        Layout.fillWidth: true
                        text: round.roundData.label || qsTr("第%1轮").arg(round.roundData.cycle ?? round.index + 1)
                        color: metrics.accent
                        font.bold: true
                    }
                    GridLayout {
                        Layout.fillWidth: true
                        columns: round.voltageOnly ? (round.wideVoltage ? 3 : 1) : width > 880 ? 2 : 1
                        uniformCellWidths: true
                        columnSpacing: metrics.gap
                        rowSpacing: metrics.gap
                        Repeater {
                            model: round.metricGroups
                            IndustrialPanel {
                                id: section
                                required property var modelData
                                readonly property var grid: page.matrix(modelData)
                                readonly property string gridUnit: grid === null ? ""
                                    : modelData.title === "接触电阻" ? "mΩ" : "ms"
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                Layout.fillHeight: true
                                touchMode: page.touchMode
                                Label {
                                    Layout.fillWidth: true
                                    text: section.modelData.title + (section.gridUnit ? "（" + section.gridUnit + "）" : "")
                                    color: metrics.accent
                                    font.bold: true
                                    font.pixelSize: metrics.bodySize
                                }
                                Rectangle {
                                    visible: round.voltageOnly
                                    Layout.fillWidth: true
                                    Layout.minimumHeight: round.wideVoltage
                                        ? (page.touchMode ? 110 : 92)
                                        : metrics.controlHeight + metrics.gap
                                    implicitHeight: voltageContent.implicitHeight + 2 * metrics.gap
                                    color: metrics.canvas
                                    radius: metrics.controlRadius
                                    ColumnLayout {
                                        id: voltageContent
                                        width: parent.width - 2 * metrics.gap
                                        anchors.centerIn: parent
                                        spacing: 4
                                        Label {
                                            Layout.fillWidth: true
                                            text: page.displayVoltage(section.modelData.rows)
                                            color: page.voltageColor(section.modelData.rows)
                                            font.pixelSize: metrics.titleSize + (round.wideVoltage ? 16 : 9)
                                            font.bold: true
                                            horizontalAlignment: Text.AlignHCenter
                                            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            text: page.voltageLimit(section.modelData.rows)
                                            color: metrics.secondaryText
                                            font.pixelSize: metrics.captionSize
                                            horizontalAlignment: Text.AlignHCenter
                                            wrapMode: Text.Wrap
                                        }
                                    }
                                }
                                GridLayout {
                                    visible: section.grid !== null
                                    Layout.fillWidth: true
                                    columns: (section.grid?.columns.length || 0) + 2
                                    uniformCellWidths: true
                                    rowSpacing: 0
                                    columnSpacing: 0
                                    Repeater {
                                        model: section.grid
                                            ? [section.modelData.title === "接触电阻" ? "触点" : "指标",
                                               ...section.grid.columns, "标准范围"] : []
                                        TableCell {
                                            required property string modelData
                                            text: modelData
                                            headerCell: true
                                            horizontalAlignment: index === 0 ? Text.AlignLeft : Text.AlignHCenter
                                            required property int index
                                        }
                                    }
                                    Repeater {
                                        model: section.grid ? section.grid.cells : []
                                        Loader {
                                            id: cell
                                            required property var modelData
                                            required property int index
                                            readonly property int groupCount: section.grid?.columns.length ?? 0
                                            readonly property bool standardColumn:
                                                index % (groupCount + 2) === groupCount + 1
                                            Layout.fillWidth: true
                                            Layout.minimumWidth: 0
                                            Layout.minimumHeight: Math.round(metrics.tableRowHeight * 0.85)
                                            Layout.preferredHeight: Math.max(Layout.minimumHeight, item?.implicitHeight ?? 0)
                                            sourceComponent: typeof modelData === "string" ? rowName : measurement
                                            Component {
                                                id: rowName
                                                TableCell {
                                                    text: cell.modelData

                                                    horizontalAlignment: cell.standardColumn ? Text.AlignHCenter : Text.AlignLeft
                                                    color: cell.standardColumn ? metrics.secondaryText : metrics.text
                                                }
                                            }
                                            Component {
                                                id: measurement
                                                MetricCell { record: cell.modelData }
                                            }
                                        }
                                    }
                                }
                                GridLayout {
                                    visible: section.grid === null && !round.voltageOnly
                                    Layout.fillWidth: true
                                    columns: 3
                                    uniformCellWidths: true
                                    rowSpacing: 0
                                    columnSpacing: 0
                                    Repeater {
                                        model: section.grid ? [] : ["指标", "实测值", "标准范围"]
                                        TableCell {
                                            required property string modelData
                                            text: modelData
                                            headerCell: true
                                        }
                                    }
                                    Repeater {
                                        model: section.grid ? 0 : section.modelData.rows.length * 3
                                        MetricCell {
                                            required property int index
                                            readonly property int column: index % 3

                                            record: section.modelData.rows[Math.floor(index / 3)]
                                            Layout.fillWidth: true
                                            text: column === 0 ? record.label + (record.channel ? " · " + record.channel : "")
                                                 : column === 1 ? record.value : record.rule || "—"
                                            horizontalAlignment: column === 0 ? Text.AlignLeft : Text.AlignHCenter
                                            color: column === 0 ? metrics.text : column === 2 ? metrics.secondaryText
                                                 : record.outcome === "不通过" ? metrics.error
                                                 : record.outcome === "通过" ? metrics.success : metrics.text
                                            Accessible.name: column === 1 ? text + " " + record.outcome : text
                                        }
                                    }
                                }
                            }
                        }
                    }
                    IndustrialPanel {
                        visible: round.voltageOnly
                        Layout.fillWidth: true
                        touchMode: page.touchMode
                        Label {
                            text: qsTr("步进执行")
                            color: metrics.accent
                            font.bold: true
                        }
                        GridLayout {
                            Layout.fillWidth: true
                            columns: 3
                            uniformCellWidths: true
                            rowSpacing: 0
                            columnSpacing: 0
                            Repeater {
                                model: ["指标", "实测值（V）", "标准范围"]
                                TableCell {
                                    required property string modelData
                                    text: modelData
                                    headerCell: true
                                }
                            }
                            Repeater {
                                model: round.voltageOnly ? round.metricGroups.length * 3 : 0
                                TableCell {
                                    required property int index
                                    readonly property int column: index % 3
                                    readonly property var group: round.metricGroups[Math.floor(index / 3)]
                                    text: column === 0 ? group.title
                                          : column === 1 ? page.displayVoltage(group.rows, false)
                                                         : page.voltageLimit(group.rows)
                                    horizontalAlignment: column === 0 ? Text.AlignLeft : Text.AlignHCenter
                                    color: column === 1 ? page.voltageColor(group.rows) : metrics.text
                                }
                            }
                        }
                        RowLayout {
                            visible: page.scanParameters.length > 0
                            Layout.fillWidth: true
                            Label { text: qsTr("扫描参数"); color: metrics.secondaryText }
                            Label {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                text: page.scanParameters || "—"
                                color: metrics.text
                                horizontalAlignment: Text.AlignRight
                                wrapMode: Text.Wrap
                            }
                        }
                        RowLayout {
                            visible: page.currentVoltage.length > 0
                            Layout.fillWidth: true
                            Label { text: qsTr("当前实测电压"); color: metrics.secondaryText }
                            Label {
                                Layout.fillWidth: true
                                text: page.currentVoltage
                                horizontalAlignment: Text.AlignRight
                                color: metrics.text
                            }
                        }
                    }
                }
            }
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            color: metrics.border
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight
            spacing: metrics.gap
            IndustrialButton {
                visible: page.reportsAvailable && page.finishedText.length > 0
                touchMode: page.touchMode
                text: "校验报告"
                icon.source: "../icons/tab-report.svg"
                onClicked: page.reportsRequested()
            }
            IndustrialButton {
                touchMode: page.touchMode
                text: "关闭"
                icon.source: dismissIcon
                onClicked: page.closeRequested()
            }
        }
    }
}
