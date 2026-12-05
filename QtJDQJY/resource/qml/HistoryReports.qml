// 作者 Liangjie，2026-11-26。校验报告使用纵向列表，保留原有查询与导出服务。
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Relay.Ui 1.0
import "common"

Rectangle {
    id: page
    property bool operationsAllowed: true
    property bool touchMode: false
    property bool filtersExpanded: false
    property string reportFilter: ""
    property string batchFilter: ""
    property string fromFilter: ""
    property string toFilter: ""
    property string modelFilter: ""
    property string resultFilter: ""
    property var models: []
    property var reports: []
    property bool batchMode: false
    property var batches: []
    property var expandedBatches: ({})
    property string archiveStatus: "自动归档：正在检查策略"
    property int currentPage: 1
    property int pageSize: 20
    property int pageCount: 1
    property int totalCount: 0
    property string feedback: ""
    property bool archiveBusy: false
    property string archivePreviewId: ""
    property string archivePreviewFile: ""
    property string archivePreviewBackup: ""
    property bool archivePreviewTemporary: false
    property string archivePath: ""
    property string archiveSummary: ""
    property var archiveReports: []
    property Item focusedFilter
    signal searchRequested()
    signal resetRequested()
    signal pageRequested(int page)
    property var retryBatchRows: []
    property string retryBatchLabel: ""
    property string retryBatchFeedback: ""
    property var retrySelectedIds: []
    signal batchRetryRequested(string id)
    signal batchRetryConfirmed(var ids)
    signal retryRequested(string id)
    signal detailsRequested(string id)
    signal exportRequested(string id, url path)
    signal deleteConfirmed(string id)
    signal batchArchiveRequested(string id)
    signal batchArchiveOpenRequested(string id)
    signal batchArchiveConfirmed(string id)
    signal archiveCreateRequested(string id, url path)
    signal archiveRelocateRequested(string id, url path)
    signal archiveRelinkRequested(string id, url path)
    signal archiveBackupRequested(string path, url destination)
    signal archiveOpenRequested(url path)
    signal archiveDetailsRequested(string path, string id)
    signal archiveExportRequested(string path, string id, url destination)
    readonly property var parentWidths: {
        // 操作列只预留单行按钮所需的宽度，余量留给编号和时间。
        const actionShare = Math.min(0.55, (page.touchMode ? 416 : 336) / Math.max(1, listing.tableWidth))
        const dataScale = (1 - actionShare) / 0.633
        return [0.041, 0.136, 0.119, 0.067, 0.135, 0.135].map(width => width * dataScale)
            .concat(actionShare)
    }

    function childWidths(aging, width) {
        const actionShare = Math.min(0.4, (page.touchMode ? 208 : 164) / Math.max(1, width))
        const dataWidths = aging ? [0.097, 0.254, 0.191, 0.12, 0.11]
                                 : [0.109, 0.283, 0.216, 0.135]
        const dataScale = (1 - actionShare) / (aging ? 0.772 : 0.743)
        return dataWidths.map(value => value * dataScale).concat(actionShare)
    }

    // 同一套比例同时用于表头、内容与分隔线，在窗口缩放时列位置保持一致。
    component ReportGridLines: Item {
        id: lines
        required property var widths
        Repeater {
            model: lines.widths.length + 1
            delegate: Rectangle {
                required property int index
                x: Math.min(lines.width - 1, Math.round(lines.width
                    * lines.widths.slice(0, index).reduce((sum, value) => sum + value, 0)))
                width: 1
                height: lines.height
                color: metrics.border
            }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: metrics.border }
    }

                        component SubReportCard: Frame {
                            id: row
                            objectName: "subReportCard"
                            property var reportData: ({})
                            property bool tabular: false
                            property bool showCycles: Boolean(reportData.aging)
                            readonly property var widths: page.childWidths(showCycles, width)
                            Layout.fillWidth: true
                            padding: tabular ? 0 : metrics.gap
                            background: IndustrialSurface {
                                touchMode: page.touchMode
                                color: row.tabular ? metrics.surface : metrics.card
                                radius: row.tabular ? 0 : metrics.controlRadius
                                border.width: row.tabular ? 0 : 1
                                ReportGridLines { anchors.fill: parent; widths: row.widths; visible: row.tabular }
                            }
                            contentItem: GridLayout {
                                columns: row.tabular ? (row.showCycles ? 6 : 5) : 1
                                columnSpacing: row.tabular ? 0 : metrics.gap
                                rowSpacing: metrics.gap

                                Repeater {
                                    model: row.tabular ? ["工位 " + String(row.reportData.slot).padStart(2, "0"),
                                         row.reportData.reportNo || "—", row.reportData.model || "—"] : []
                                    delegate: Label {
                                        required property string modelData
                                        required property int index
                                        Layout.preferredWidth: row.width * row.widths[index]
                                        Layout.minimumWidth: 0
                                        leftPadding: 8
                                        text: modelData
                                        color: metrics.text
                                        wrapMode: Text.WrapAnywhere
                                    }
                                }
                                RowLayout {
                                    visible: !row.tabular
                                    Layout.fillWidth: true
                                    Label {
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        text: "工位 " + (row.reportData.slot || "—") + " · 编号 " + (row.reportData.reportNo || row.reportData.taskNo || "—")
                                        color: metrics.text
                                        font.pixelSize: metrics.titleSize
                                        font.bold: true
                                        wrapMode: Text.WrapAnywhere
                                    }
                                    ResultBadge {
                                        touchMode: page.touchMode
                                        text: page.reportState(row.reportData)
                                        tone: text === "已完成" ? "pass" : text === "执行中" ? "active" : "neutral"
                                    }
                                }
                                Item {
                                    visible: row.tabular
                                    Layout.preferredWidth: row.width * row.widths[3]
                                    implicitHeight: statusBadge.implicitHeight
                                    ResultBadge {
                                        id: statusBadge
                                        x: 8
                                        anchors.verticalCenter: parent.verticalCenter
                                        touchMode: page.touchMode
                                        text: page.reportState(row.reportData)
                                        tone: text === "已完成" ? "pass" : text === "执行中" ? "active" : "neutral"
                                    }
                                }
                                Label {
                                    visible: row.tabular && row.showCycles
                                    Layout.preferredWidth: row.width * row.widths[4]
                                    leftPadding: 8
                                    text: row.reportData.cycles || "—"
                                    color: metrics.text
                                }
                                // 字段两列排布，一张子报告卡的高度约为原先的一半。
                                GridLayout {
                                    id: detailGrid
                                    visible: !row.tabular
                                    Layout.fillWidth: true
                                    columns: row.width >= 560 ? 2 : 1
                                    uniformCellWidths: true
                                    columnSpacing: 2 * metrics.gap
                                    CardRow { label: "设备型号"; value: row.reportData.model || "—" }
                                    CardRow { visible: !page.batchMode; label: "序列号"; value: row.reportData.serial || "—" }
                                    CardRow { visible: row.showCycles; label: "轮询次数"; value: row.reportData.cycles || "—" }
                                    // 展开的工位已在主任务卡片里显示批次号，这里不再重复。
                                    CardRow {
                                        visible: !page.batchMode
                                        Layout.columnSpan: detailGrid.columns
                                        label: "批次"
                                        value: row.reportData.taskNo || "—"
                                    }
                                    CardRow {
                                        Layout.columnSpan: detailGrid.columns
                                        visible: !page.batchMode
                                        label: "校验时间"
                                        value: (row.reportData.started || "—") + "  →  " + (row.reportData.finished || "—")
                                    }
                                }
                                RowLayout {
                                    Layout.fillWidth: !row.tabular
                                    Layout.preferredWidth: row.tabular ? row.width * row.widths[row.widths.length - 1] : implicitWidth
                                    Layout.topMargin: row.tabular ? 6 : 0
                                    Layout.bottomMargin: Layout.topMargin
                                    spacing: metrics.controlSpacing
                                    Item { Layout.fillWidth: true }
                                    ReportAction {
                                        Layout.minimumHeight: row.tabular && !page.touchMode ? 32 : metrics.controlHeight
                                        text: "详情"
                                        icon.source: "../icons/action-view.svg"
                                        onClicked: page.detailsRequested(row.reportData.id)
                                    }

                                    ReportAction {
                                        Layout.minimumHeight: row.tabular && !page.touchMode ? 32 : metrics.controlHeight
                                        Layout.rightMargin: row.tabular ? 8 : 0
                                        text: "PDF"
                                        enabled: page.operationsAllowed
                                        Accessible.name: "导出 PDF"
                                        icon.source: "../icons/action-export.svg"
                                        onClicked: {
                                            const recordId = row.reportData.id
                                            const selected = IndustrialFilePicker.choose(page, IndustrialFilePicker.SaveFile,
                                                                                         "导出报告", row.reportData.suggestedFile,
                                                                                         "PDF (*.pdf)", "pdf")
                                            if (String(selected).length > 0)
                                                page.exportRequested(recordId, selected)
                                        }
                                    }

                                }
                            }
                        }
    UiMetrics { id: metrics; touch: page.touchMode }
    KeyboardAvoidance {
        id: keyboard
        target: page
        enabled: page.visible && Boolean(page.focusedFilter?.activeFocus)
    }
    color: metrics.surface
    function batchState(batch) {
        if (batch.archived)
            return "已归档"
        if (batch.calibStatus === "RUNNING" || batch.calibStatus === "PENDING")
            return "执行中"
        const children = batch.children || []
        return batch.calibStatus === "COMPLETED" && children.length > 0
               && children.every(report => reportState(report) === "已完成") ? "已完成" : "未完成"
    }

    function reportState(report) {
        if (report.result === "PENDING" && (report.calibStatus === "RUNNING" || report.calibStatus === "PENDING"))
            return "执行中"
        const finished = report.result === "PASS" || report.result === "FAIL"
        return finished && report.plannedRounds > 0 && report.completedRounds >= report.plannedRounds
               ? "已完成" : "未完成"
    }

    function showArchiveConfirmation() { confirmArchive.open() }
    function showArchive() { archivePopup.open() }
    function showBatchRetry() {
        retrySelectedIds = []
        batchRetryPopup.open()
    }
    function closeBatchRetry() { batchRetryPopup.close() }
    function selectRetry(id, selected) {
        const ids = retrySelectedIds.filter(value => value !== id)
        if (selected) ids.push(id)
        retrySelectedIds = ids
    }
    Popup {
        id: batchRetryPopup
        objectName: "batchRetryPopup"
        readonly property var columnWidths: [0.135, 0.195, 0.24, 0.43]
        readonly property int rowHeight: page.touchMode ? 52 : 44
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        focus: true
        width: Math.min(720, parent.width - 24)
        height: Math.min(116 + 40 + page.retryBatchRows.length * rowHeight
                         + (page.retryBatchFeedback.length ? 40 : 0), parent.height - 24)
        padding: 16
        background: IndustrialSurface { touchMode: page.touchMode; color: metrics.surface }
        contentItem: ColumnLayout {
            spacing: metrics.gap
            Label {
                text: "继续试验"
                Layout.fillWidth: true
                font.bold: true
                font.pixelSize: metrics.titleSize
                color: metrics.text
            }
            ListView {
                id: retryList
                objectName: "batchRetryList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: page.retryBatchRows
                ScrollBar.vertical: ScrollBar {}
                header: Row {
                    width: retryList.width
                    Repeater {
                        model: ["选择", "工位", "上次结果", "上次完成时间"]
                        Label {
                            required property int index
                            required property string modelData
                            width: retryList.width * batchRetryPopup.columnWidths[index]
                            height: 40
                            leftPadding: 8
                            verticalAlignment: Text.AlignVCenter
                            text: modelData
                            color: metrics.secondaryText
                            font.bold: true
                            background: Rectangle { color: metrics.card; border.color: metrics.border }
                        }
                    }
                }
                delegate: Item {
                    id: retryRow
                    required property var modelData
                    width: retryList.width
                    height: batchRetryPopup.rowHeight
                    ReportGridLines { anchors.fill: parent; widths: batchRetryPopup.columnWidths }
                    Row {
                        anchors.fill: parent
                        Item {
                            width: retryRow.width * batchRetryPopup.columnWidths[0]
                            height: parent.height
                            IndustrialCheckBox {
                                objectName: "batchRetryCheck"
                                x: 8
                                anchors.verticalCenter: parent.verticalCenter
                                touchMode: page.touchMode
                                Accessible.name: "选择工位 " + retryRow.modelData.slot
                                enabled: retryRow.modelData.available
                                checked: page.retrySelectedIds.includes(retryRow.modelData.id)
                                onToggled: page.selectRetry(retryRow.modelData.id, checked)
                            }
                        }
                        Label {
                            width: retryRow.width * batchRetryPopup.columnWidths[1]
                            height: parent.height
                            leftPadding: 8
                            verticalAlignment: Text.AlignVCenter
                            text: "工位 " + String(retryRow.modelData.slot).padStart(2, "0")
                            color: metrics.text
                        }
                        Item {
                            width: retryRow.width * batchRetryPopup.columnWidths[2]
                            height: parent.height
                            ResultBadge {
                                x: 8
                                anchors.verticalCenter: parent.verticalCenter
                                touchMode: page.touchMode
                                text: ({"PASS": "通过", "FAIL": "未通过", "ABORTED": "已中止", "PENDING": "未完成"})[retryRow.modelData.result] || "—"
                                tone: retryRow.modelData.result === "PASS" ? "pass" : "neutral"
                            }
                        }
                        Label {
                            width: retryRow.width * batchRetryPopup.columnWidths[3]
                            height: parent.height
                            leftPadding: 8
                            verticalAlignment: Text.AlignVCenter
                            text: retryRow.modelData.available ? (retryRow.modelData.finished || "—") : retryRow.modelData.reason
                            color: retryRow.modelData.available ? metrics.text : metrics.error
                            elide: Text.ElideRight
                            ToolTip.visible: truncated && retryHover.hovered
                            ToolTip.text: text
                            HoverHandler { id: retryHover }
                        }
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                text: page.retryBatchFeedback
                visible: text.length > 0
                color: metrics.error
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.fillWidth: true
                Label { Layout.fillWidth: true; text: "已选 " + page.retrySelectedIds.length + " 个工位"; color: metrics.text }
                IndustrialButton {
                    touchMode: page.touchMode
                    text: "取消"
                    icon.source: dismissIcon
                    onClicked: batchRetryPopup.close()
                }
                IndustrialButton {
                    objectName: "confirmBatchRetryButton"
                    touchMode: page.touchMode
                    primary: true
                    text: "载入工作台"
                    icon.source: "../icons/tab-task.svg"
                    enabled: page.retrySelectedIds.length > 0
                    onClicked: page.batchRetryConfirmed(page.retrySelectedIds)
                }
            }
        }
    }

    Popup {
        id: archivePopup
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        focus: true
        width: Math.min(760, parent.width - 24)
        height: Math.min(540, parent.height - 24)
        background: IndustrialSurface { touchMode: page.touchMode }
        contentItem: ColumnLayout {
            Label {
                text: "归档报告（只读）"
                font.bold: true
                color: metrics.text
            }
            Label {
                Layout.fillWidth: true
                text: page.archivePath
                elide: Text.ElideMiddle
                color: metrics.secondaryText
            }
            ReportAction {
                text: page.archiveBusy ? "后台处理中…" : "备份此归档"
                enabled: page.operationsAllowed && !page.archiveBusy
                icon.source: "../icons/action-export.svg"
                onClicked: {
                    const target = IndustrialFilePicker.choose(page, IndustrialFilePicker.SaveFile,
                        "备份归档并校验", "", "SQLite 归档 (*.db)", "db")
                    if (String(target).length)
                        page.archiveBackupRequested(page.archivePath, target)
                }
            }
            Label {
                Layout.fillWidth: true
                text: page.archiveSummary
                color: metrics.secondaryText
                wrapMode: Text.Wrap
            }
            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: metrics.gap
                model: page.archiveReports
                ScrollBar.vertical: ScrollBar {}
                delegate: Frame {
                    id: archived
                    required property var modelData
                    width: ListView.view.width
                    background: IndustrialSurface { touchMode: page.touchMode }
                    contentItem: ColumnLayout {
                        Label {
                            Layout.fillWidth: true
                            text: archived.modelData.reportNo + " · 工位 " + archived.modelData.slot
                            color: metrics.text
                            wrapMode: Text.Wrap
                        }
                        Label {
                            text: archived.modelData.serial + " · " + archived.modelData.result
                            color: metrics.secondaryText
                        }
                        RowLayout {
                            ReportAction {
                                text: "详情"
                                icon.source: "../icons/action-view.svg"
                                onClicked: page.archiveDetailsRequested(page.archivePath, archived.modelData.id)
                            }
                            ReportAction {
                                text: "导出 PDF"
                                enabled: page.operationsAllowed
                                icon.source: "../icons/action-export.svg"
                                onClicked: {
                                    const selected = IndustrialFilePicker.choose(page, IndustrialFilePicker.SaveFile,
                                        "导出归档报告", "", "PDF (*.pdf)", "pdf")
                                    if (String(selected).length)
                                        page.archiveExportRequested(page.archivePath, archived.modelData.id, selected)
                                }
                            }
                        }
                    }
                }
            }
            ReportAction { text: "关闭"; icon.source: dismissIcon; onClicked: archivePopup.close() }
        }
    }

    component ReportAction: IndustrialButton {
        enabled: !page.archiveBusy
        touchMode: page.touchMode
        Layout.minimumHeight: metrics.controlHeight
    }

    component CardRow: ColumnLayout {
        id: field
        required property string label
        required property string value
        Layout.fillWidth: true
        spacing: 4
        RowLayout {
            Layout.fillWidth: true
            spacing: metrics.gap
            Label {
                Layout.preferredWidth: metrics.bodySize * 5
                text: field.label
                color: metrics.secondaryText
                font.pixelSize: metrics.bodySize
            }
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: field.value
                horizontalAlignment: Text.AlignRight
                color: metrics.text
                font.pixelSize: metrics.bodySize
                wrapMode: Text.WrapAnywhere
            }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: metrics.border }
    }

    function outlineIcon(path) {
        return "data:image/svg+xml," + encodeURIComponent(
            '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24">'
            + '<path d="' + path + '" fill="none" stroke="black" stroke-width="2"'
            + ' stroke-linecap="round" stroke-linejoin="round"/></svg>')
    }

    ActionDialog {
        id: confirmArchive
        implicitHeight: topPadding + bottomPadding + header.implicitHeight
                        + footer.implicitHeight + 2 * spacing + archiveMessage.contentHeight
        touchMode: page.touchMode
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(680, page.width - 24)
        title: "归档主任务"
        modal: true
        confirmText: "归档"
        onAccepted: page.batchArchiveConfirmed(page.archivePreviewId)
        contentItem: Label {
            id: archiveMessage
            width: confirmArchive.availableWidth
            text: "归档文件： " + page.archivePreviewFile + "\n备份文件： " + page.archivePreviewBackup
                  + "\n\n归档后仍可查看报告，不能续跑或复测。"
                  + (page.archivePreviewTemporary ? "\n当前使用临时目录，建议先到系统设置更换目录。" : "")
            wrapMode: Text.WrapAnywhere
        }
    }

    ActionDialog {
        id: confirmDelete
        touchMode: page.touchMode
        property var report: null
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(420, page.width - 24)
        title: "删除主任务"
        modal: true
        confirmText: "删除"
        destructive: true
        onAccepted: if (report) page.deleteConfirmed(report.id)
        contentItem: Label {
            wrapMode: Text.Wrap
            text: confirmDelete.report
                  ? "确定删除 " + confirmDelete.report.taskNo
                    + "？"
                  : ""
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: metrics.gap
        anchors.bottomMargin: metrics.gap + keyboard.inset
        spacing: metrics.gap

        Frame {
            Layout.fillWidth: true
            Layout.fillHeight: true
            padding: page.touchMode ? metrics.gap : 20
            background: IndustrialSurface { touchMode: page.touchMode; color: metrics.surface }
            contentItem: GridLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                columns: width >= (page.touchMode ? 1040 : 740) ? 2 : 1
                columnSpacing: metrics.gap
                rowSpacing: metrics.gap

                Label {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: (page.batchMode ? "试验记录（" : "报告列表（") + page.totalCount + " 条）"
                    color: metrics.text
                    font.pixelSize: metrics.bodySize
                    font.bold: true
                    elide: Text.ElideRight
                }

                IndustrialPanel {
                    Layout.fillWidth: parent.columns === 1
                    Layout.alignment: Qt.AlignRight
                    Layout.minimumWidth: 0
                    touchMode: page.touchMode

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: metrics.controlSpacing

                        IndustrialTextField {
                            id: numberSearch
                            Layout.preferredWidth: 195
                            Layout.preferredHeight: page.touchMode ? metrics.controlHeight : 42
                            Layout.minimumWidth: 96
                            Layout.fillWidth: true
                            touchMode: page.touchMode
                            text: page.reportFilter
                            placeholderText: "输入任务编号"
                            clearable: true
                            onCleared: {
                                page.reportFilter = ""
                                page.searchRequested()
                            }
                            Accessible.name: "任务编号"
                            onTextEdited: page.reportFilter = text
                            onActiveFocusChanged: page.focusedFilter = activeFocus ? numberSearch : null
                            onAccepted: searchButton.clicked()
                        }
                        ReportAction {
                            id: searchButton
                            Layout.minimumHeight: page.touchMode ? metrics.controlHeight : 42
                            primary: true
                            text: "查询"
                            icon.source: page.outlineIcon("M10 17a7 7 0 1 0 0-14 7 7 0 0 0 0 14m5-2 5 5")
                            onClicked: {
                                Qt.inputMethod.hide()
                                page.searchRequested()
                            }
                        }
                        ReportAction {
                            objectName: "refreshReportsButton"
                            Layout.minimumHeight: page.touchMode ? metrics.controlHeight : 42
                            text: refreshFeedback.running ? "已刷新" : "刷新"
                            Accessible.name: "刷新报告列表"
                            icon.source: "../icons/action-reset.svg"
                            enabled: !page.archiveBusy
                            onClicked: {
                                refreshFeedback.stop()
                                page.searchRequested()
                                if (!page.feedback.length)
                                    refreshFeedback.restart()
                            }
                            Timer {
                                id: refreshFeedback
                                interval: 2000
                            }
                        }
                        ReportAction {
                            objectName: "openArchiveButton"
                            Layout.minimumHeight: page.touchMode ? metrics.controlHeight : 42
                            text: page.archiveBusy ? "后台处理中…" : "打开归档"
                            enabled: !page.archiveBusy
                            icon.source: "../icons/tab-report.svg"
                            onClicked: {
                                const selected = IndustrialFilePicker.choose(page, IndustrialFilePicker.OpenFile,
                                    "打开并校验归档", "", "SQLite 归档 (*.db)", "db")
                                if (String(selected).length) page.archiveOpenRequested(selected)
                            }
                        }
                    }
                }

                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.columnSpan: parent.columns
                    Layout.minimumWidth: 0
                    ColumnLayout {
                        anchors.fill: parent
                        spacing: metrics.gap

                        ListView {
                            id: listing
                            objectName: "reportListing"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            spacing: page.batchMode ? 0 : metrics.gap
                            onModelChanged: positionViewAtBeginning()
                            ScrollBar.vertical: ScrollBar {}
                            model: page.batchMode ? page.batches : page.reports
                            // 窄屏横向浏览整张表，表头和子表随主表一起移动。
                            readonly property bool tabular: page.batchMode
                            readonly property real tableWidth: tabular ? Math.max(width, page.touchMode ? 1180 : 1080) : width
                            contentWidth: tableWidth
                            flickableDirection: Flickable.AutoFlickIfNeeded
                            boundsBehavior: Flickable.StopAtBounds
                            ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }
                            header: ColumnLayout {
                                width: listing.tableWidth
                                spacing: 0
                                Label {
                                    Layout.fillWidth: true
                                    visible: listing.count === 0
                                    text: "暂无符合条件的报告"
                                    horizontalAlignment: Text.AlignHCenter
                                    color: metrics.secondaryText
                                    padding: metrics.gap
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    visible: page.batchMode && listing.count > 0 && listing.tabular
                                    spacing: 0
                                    Repeater {
                                        model: ["序号", "编号", "试验类型", "工位数量", "开始时间", "结束时间", "操作"]
                                        delegate: Label {
                                            required property string modelData
                                            required property int index
                                            Layout.preferredWidth: listing.tableWidth * page.parentWidths[index]
                                            Layout.minimumWidth: 0
                                            text: modelData
                                            color: metrics.secondaryText
                                            font.bold: true
                                            leftPadding: 8
                                            topPadding: metrics.gap
                                            bottomPadding: metrics.gap
                                            background: Rectangle { color: metrics.card; border.color: metrics.border }
                                        }
                                    }
                                }
                            }
                            delegate: ColumnLayout {
                                id: batchCell
                                required property var modelData
                                required property int index
                                readonly property bool aging: Boolean(modelData.aging)
                                width: listing.tableWidth
                                spacing: metrics.gap
                                SubReportCard { visible: !page.batchMode; reportData: batchCell.modelData }
                                Frame {
                                    visible: page.batchMode
                                    Layout.fillWidth: true
                                    leftPadding: listing.tabular ? 0 : metrics.gap
                                    rightPadding: leftPadding
                                    topPadding: listing.tabular ? 0 : metrics.gap
                                    bottomPadding: listing.tabular ? 0 : topPadding + 1
                                    background: Rectangle {
                                        color: metrics.surface
                                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: metrics.border }
                                    }
                                    contentItem: ColumnLayout {
                                        spacing: 0
                                        Item {
                                            Layout.fillWidth: true
                                            implicitHeight: batchHeader.implicitHeight
                                            ReportGridLines {
                                                anchors.fill: parent
                                                widths: page.parentWidths
                                                visible: listing.tabular
                                            }
                                            GridLayout {
                                                width: parent.width
                                                id: batchHeader
                                                readonly property bool compact: !listing.tabular
                                                columns: compact ? 2 : 7
                                                columnSpacing: compact ? metrics.gap : 0
                                                rowSpacing: metrics.gap
                                                Repeater {
                                                    model: [
                                                        ["序号", (page.currentPage - 1) * page.pageSize + batchCell.index + 1],
                                                        ["编号", batchCell.modelData.taskNo || "—"],
                                                        ["试验类型", batchCell.modelData.testType || "—"],
                                                        ["工位数量", batchCell.modelData.stationCount],
                                                        ["开始时间", batchCell.modelData.started || "—"],
                                                        ["结束时间", page.batchState(batchCell.modelData) === "执行中"
                                                            ? "—" : (batchCell.modelData.finished || "—")]
                                                    ]
                                                    delegate: Label {
                                                        required property var modelData
                                                        required property int index
                                                        Layout.fillWidth: batchHeader.compact
                                                        Layout.minimumWidth: 0
                                                        Layout.preferredWidth: batchHeader.compact ? implicitWidth : listing.tableWidth * page.parentWidths[index]
                                                        leftPadding: batchHeader.compact ? 0 : 8
                                                        text: (batchHeader.compact ? modelData[0] + " " : "") + modelData[1]
                                                        color: metrics.text
                                                        font.bold: index === 0
                                                        font.pixelSize: metrics.bodySize
                                                        wrapMode: batchHeader.compact ? Text.WrapAnywhere : Text.NoWrap
                                                        elide: index === 1 ? Text.ElideMiddle : Text.ElideRight
                                                        ToolTip.visible: truncated && cellHover.hovered
                                                        ToolTip.text: text
                                                        HoverHandler { id: cellHover }
                                                    }
                                                }
                                                Flickable {
                                                    id: actionStrip
                                                    objectName: "batchActionStrip"
                                                    Layout.fillWidth: batchHeader.compact
                                                    Layout.minimumWidth: 0
                                                    Layout.columnSpan: batchHeader.compact ? 2 : 1
                                                    Layout.preferredWidth: batchHeader.compact ? actions.implicitWidth : listing.tableWidth * page.parentWidths[6]
                                                    implicitHeight: actions.implicitHeight + 12
                                                    contentWidth: Math.max(width, actions.implicitWidth + 8)
                                                    contentHeight: height
                                                    flickableDirection: Flickable.HorizontalFlick
                                                    boundsBehavior: Flickable.StopAtBounds
                                                    interactive: contentWidth > width
                                                    clip: true
                                                    RowLayout {
                                                        id: actions
                                                        x: actionStrip.contentWidth - width - 8
                                                        y: 6
                                                        spacing: metrics.controlSpacing
                                                        ReportAction {
                                                            objectName: "expandBatchButton"
                                                            text: page.expandedBatches[batchCell.modelData.id] ? "收起" : "工位"
                                                            icon.source: "../icons/action-view.svg"
                                                            onClicked: {
                                                                const expanded = Object.assign({}, page.expandedBatches)
                                                                expanded[batchCell.modelData.id] = !expanded[batchCell.modelData.id]
                                                                page.expandedBatches = expanded
                                                            }
                                                        }
                                                        ReportAction {
                                                            visible: batchCell.aging
                                                            text: "续试"
                                                            icon.source: "../icons/action-start.svg"
                                                            enabled: page.operationsAllowed && !page.archiveBusy && !batchCell.modelData.archived
                                                                     && batchCell.modelData.pending === 0 && batchCell.modelData.canResume
                                                            onClicked: {
                                                                page.batchRetryRequested(batchCell.modelData.representativeId)
                                                            }
                                                        }
                                                        ReportAction {
                                                            objectName: "archiveBatchButton"
                                                            text: batchCell.modelData.archived ? "查看归档" : "归档"
                                                            icon.source: "../icons/tab-report.svg"
                                                            enabled: !page.archiveBusy && (batchCell.modelData.archived
                                                                     || (page.operationsAllowed && batchCell.modelData.pending === 0
                                                                         && (batchCell.modelData.calibStatus === "COMPLETED"
                                                                             || batchCell.modelData.calibStatus === "ABORTED")))
                                                            onClicked: {
                                                                if (batchCell.modelData.archived)
                                                                    page.batchArchiveOpenRequested(batchCell.modelData.id)
                                                                else
                                                                    page.batchArchiveRequested(batchCell.modelData.id)
                                                            }
                                                        }
                                                        ReportAction {
                                                            text: "删除"
                                                            Accessible.name: "删除主任务"
                                                            destructive: true
                                                            icon.source: "../icons/action-delete.svg"
                                                            enabled: page.operationsAllowed && !page.archiveBusy && batchCell.modelData.pending === 0
                                                                     && (batchCell.modelData.calibStatus === "COMPLETED"
                                                                         || batchCell.modelData.calibStatus === "ABORTED")
                                                            onClicked: {
                                                                confirmDelete.report = batchCell.modelData
                                                                confirmDelete.open()
                                                            }
                                                        }
                                                }
                                            }
                                            }
                                        }
                                        ReportAction {
                                            visible: Boolean(batchCell.modelData.archived)
                                            text: "重新定位归档"
                                            enabled: page.operationsAllowed
                                            icon.source: "../icons/tab-report.svg"
                                            onClicked: {
                                                const selected = IndustrialFilePicker.choose(page, IndustrialFilePicker.OpenFile,
                                                    "选择原归档文件", "", "SQLite 归档 (*.db)", "db")
                                                if (String(selected).length) page.archiveRelinkRequested(batchCell.modelData.representativeId, selected)
                                            }
                                        }
                                        Frame {
                                            id: subTable
                                            visible: Boolean(page.expandedBatches[batchCell.modelData.id])
                                            Layout.fillWidth: true
                                            Layout.leftMargin: 20
                                            Layout.rightMargin: 8
                                            Layout.topMargin: 6
                                            Layout.bottomMargin: 6
                                            padding: 8
                                            leftPadding: 10
                                            background: IndustrialSurface {
                                                touchMode: page.touchMode
                                                color: metrics.surface
                                                Rectangle {
                                                    x: 1
                                                    y: 3
                                                    width: 2
                                                    height: parent.height - 6
                                                    radius: 1
                                                    color: metrics.accent
                                                }
                                            }
                                            contentItem: ColumnLayout {
                                                spacing: listing.tabular ? 0 : metrics.gap
                                                RowLayout {
                                                    id: childHeader
                                                    visible: listing.tabular
                                                    Layout.fillWidth: true
                                                    spacing: 0
                                                    Repeater {
                                                        model: batchCell.aging
                                                               ? ["工位", "编号", "设备型号", "状态", "轮询次数", "操作"]
                                                               : ["工位", "编号", "设备型号", "状态", "操作"]
                                                        delegate: Label {
                                                            required property string modelData
                                                            required property int index
                                                            Layout.preferredWidth: subTable.availableWidth * page.childWidths(batchCell.aging, subTable.availableWidth)[index]
                                                            text: modelData
                                                            padding: 8
                                                            color: metrics.secondaryText
                                                            font.bold: true
                                                            background: Rectangle { color: metrics.card; border.color: metrics.border }
                                                        }
                                                    }
                                                }
                                                Repeater {
                                                    model: subTable.visible ? batchCell.modelData.children : []
                                                    delegate: SubReportCard {
                                                        required property var modelData
                                                        reportData: modelData
                                                        tabular: listing.tabular
                                                        showCycles: batchCell.aging
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // 翻页按钮与页码靠拢居中，不再分居两端。
        RowLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignHCenter
            visible: page.pageCount > 1
            spacing: metrics.gap
            IndustrialButton {
                touchMode: page.touchMode
                text: "上一页"
                icon.source: "data:image/svg+xml," + encodeURIComponent('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path d="M20 12H5m6-6-6 6 6 6" fill="none" stroke="black" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"/></svg>')
                Layout.minimumHeight: metrics.controlHeight
                enabled: page.currentPage > 1
                onClicked: page.pageRequested(page.currentPage - 1)
            }
            Label {
                horizontalAlignment: Text.AlignHCenter
                text: page.currentPage + " / " + page.pageCount + " · 共 " + page.totalCount + " 条"
                color: metrics.text
            }
            IndustrialButton {
                touchMode: page.touchMode
                text: "下一页"
                icon.source: "../icons/home-arrow.svg"
                Layout.minimumHeight: metrics.controlHeight
                enabled: page.currentPage < page.pageCount
                onClicked: page.pageRequested(page.currentPage + 1)
            }
        }
    }
}
