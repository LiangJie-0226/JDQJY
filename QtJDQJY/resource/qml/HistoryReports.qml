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
                        component SubReportCard: Frame {
                            id: row
                            objectName: "subReportCard"
                            property var reportData: ({})
                            property bool tabular: false
                            Layout.fillWidth: true
                            padding: metrics.gap
                            background: IndustrialSurface { touchMode: page.touchMode }
                            contentItem: GridLayout {
                                columns: row.tabular ? 5 : 1
                                uniformCellWidths: row.tabular
                                columnSpacing: metrics.gap
                                rowSpacing: metrics.gap

                                Repeater {
                                    model: row.tabular ? [String(row.reportData.slot || "—"),
                                         row.reportData.reportNo || row.reportData.taskNo || "—"] : []
                                    delegate: Label {
                                        required property string modelData
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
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
                                ResultBadge {
                                    visible: row.tabular
                                    Layout.preferredWidth: metrics.bodySize * 6
                                    touchMode: page.touchMode
                                    text: page.reportState(row.reportData)
                                    tone: text === "已完成" ? "pass" : text === "执行中" ? "active" : "neutral"
                                }
                                Label {
                                    visible: row.tabular
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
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
                                    CardRow { visible: !page.batchMode; label: "继电器型号"; value: row.reportData.model || "—" }
                                    CardRow { visible: !page.batchMode; label: "序列号"; value: row.reportData.serial || "—" }
                                    CardRow { label: "轮询次数"; value: row.reportData.cycles || "—" }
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
                                    Layout.fillWidth: true
                                    spacing: metrics.gap
                                    ReportAction {
                                        visible: !page.batchMode
                                        text: "整批重新试验"
                                        icon.source: "../icons/action-reset.svg"
                                        enabled: page.operationsAllowed && !page.archiveBusy && !row.reportData.archived
                                        onClicked: page.batchRetryRequested(row.reportData.id)
                                    }
                                    Item { Layout.fillWidth: true }
                                    ReportAction {
                                        text: "详情"
                                        icon.source: "../icons/action-view.svg"
                                        onClicked: page.detailsRequested(row.reportData.id)
                                    }

                                    ReportAction {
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
        retrySelectedIds = retryBatchRows.filter(row => row.available).map(row => row.id)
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
        readonly property bool compact: metrics.compactViewport(page.width, page.height)
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        focus: true
        width: Math.min(800, parent.width - 24)
        height: Math.min(650, parent.height - 24)
        padding: metrics.gap
        background: IndustrialSurface { touchMode: page.touchMode }
        contentItem: ColumnLayout {
            spacing: batchRetryPopup.compact ? 6 : metrics.gap
            Label {
                text: "继续或重新试验 · " + page.retryBatchLabel
                Layout.fillWidth: true
                elide: Text.ElideRight
                font.bold: true
                font.pixelSize: metrics.titleSize
                color: metrics.text
            }
            ListView {
                objectName: "batchRetryList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: batchRetryPopup.compact ? 2 : 6
                model: page.retryBatchRows
                ScrollBar.vertical: ScrollBar {}
                delegate: Frame {
                    id: retryRow
                    required property var modelData
                    width: ListView.view.width
                    padding: batchRetryPopup.compact ? 2 : 8
                    background: IndustrialSurface { touchMode: page.touchMode; color: metrics.card }
                    contentItem: RowLayout {
                        IndustrialCheckBox {
                            objectName: "batchRetryCheck"
                            implicitHeight: batchRetryPopup.compact ? 44 : metrics.controlHeight
                            Layout.preferredHeight: implicitHeight
                            Layout.maximumHeight: implicitHeight
                            touchMode: page.touchMode
                            text: "工位 " + retryRow.modelData.slot
                            enabled: retryRow.modelData.available
                            checked: page.retrySelectedIds.indexOf(retryRow.modelData.id) >= 0
                            onToggled: page.selectRetry(retryRow.modelData.id, checked)
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: (retryRow.modelData.model || "—") + " · SN " + (retryRow.modelData.serial || "—")
                                elide: Text.ElideRight
                                color: metrics.text
                            }
                            Label {
                                Layout.fillWidth: true
                                text: retryRow.modelData.rounds + " 轮 · " + retryRow.modelData.reason
                                wrapMode: Text.Wrap
                                color: retryRow.modelData.available ? metrics.secondaryText : metrics.error
                            }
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

        GridLayout {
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

                    ReportAction {
                        text: page.filtersExpanded ? "收起查询" : "展开查询"
                        icon.source: page.outlineIcon("M10 17a7 7 0 1 0 0-14 7 7 0 0 0 0 14m5-2 5 5")
                        onClicked: {
                            if (page.filtersExpanded)
                                Qt.inputMethod.hide()
                            page.filtersExpanded = !page.filtersExpanded
                        }
                    }
                    ReportAction {
                        objectName: "refreshReportsButton"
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

            IndustrialPanel {
                visible: page.filtersExpanded
                Layout.columnSpan: parent.columns
                Layout.fillWidth: true
                touchMode: page.touchMode
                GridLayout {
                    Layout.fillWidth: true
                    columns: width >= 720 ? 3 : width >= 420 ? 2 : 1
                    columnSpacing: metrics.controlSpacing
                    rowSpacing: metrics.controlSpacing
                    Repeater {
                        model: [
                            { key: "reportFilter", label: "报告编号 / DUT", hint: "报告编号 / DUT / 任务编号" },
                            { key: "batchFilter", label: "批次号", hint: "批次号" },
                            { key: "fromFilter", label: "起始日期", hint: "YYYY-MM-DD" },
                            { key: "toFilter", label: "结束日期", hint: "YYYY-MM-DD" }
                        ]
                        delegate: IndustrialTextField {
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            touchMode: page.touchMode
                            text: page[modelData.key]
                            placeholderText: modelData.hint
                            Accessible.name: modelData.label
                            onTextEdited: page[modelData.key] = text
                            onActiveFocusChanged: page.focusedFilter = activeFocus ? this : null
                            onAccepted: {
                                Qt.inputMethod.hide()
                                page.searchRequested()
                            }
                        }
                    }
                    IndustrialComboBox {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        touchMode: page.touchMode
                        Accessible.name: "型号"
                        model: page.models
                        textRole: "label"
                        valueRole: "code"
                        currentIndex: indexOfValue(page.modelFilter)
                        onActivated: page.modelFilter = currentValue
                    }
                    IndustrialComboBox {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        touchMode: page.touchMode
                        Accessible.name: "结果"
                        model: [
                            { label: "全部结果", code: "" },
                            { label: "通过", code: "PASS" },
                            { label: "不通过", code: "FAIL" }
                        ]
                        textRole: "label"
                        valueRole: "code"
                        currentIndex: indexOfValue(page.resultFilter)
                        onActivated: page.resultFilter = currentValue
                    }
                }
                RowLayout {
                    Layout.alignment: Qt.AlignRight
                    ReportAction {
                        text: "重置"
                        icon.source: "../icons/action-reset.svg"
                        onClicked: page.resetRequested()
                    }
                    ReportAction {
                        primary: true
                        text: "查询"
                        onClicked: {
                            Qt.inputMethod.hide()
                            page.searchRequested()
                        }
                    }
                }
            }

            IndustrialSurface {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.columnSpan: parent.columns
                Layout.minimumWidth: 0
                touchMode: page.touchMode
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: metrics.gap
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
                        readonly property bool tabular: width >= (page.touchMode ? 1180 : 1080)
                        readonly property bool wrapTouchActions: page.touchMode && width < 1350
                        readonly property real actionsWidth: page.touchMode ? (wrapTouchActions ? 240 : 440) : 350
                        header: ColumnLayout {
                            width: listing.width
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
                                Layout.leftMargin: metrics.gap
                                Layout.rightMargin: metrics.gap
                                visible: page.batchMode && listing.count > 0 && listing.tabular
                                spacing: metrics.gap
                                Repeater {
                                    model: ["编号", "型号", "工位数量", "开始时间", "结束时间", "状态", "操作"]
                                    delegate: Label {
                                        required property string modelData
                                        required property int index
                                        Layout.fillWidth: index !== 6
                                        Layout.preferredWidth: index === 6 ? listing.actionsWidth : [170, 150, 65, 144, 144, 72][index]
                                        Layout.minimumWidth: 0
                                        text: modelData
                                        color: metrics.secondaryText
                                        font.bold: true
                                        topPadding: metrics.gap
                                        bottomPadding: metrics.gap
                                    }
                                }
                            }
                        }
                        delegate: ColumnLayout {
                            id: batchCell
                            required property var modelData
                            width: listing.width
                            spacing: metrics.gap
                            SubReportCard { visible: !page.batchMode; reportData: batchCell.modelData }
                            Frame {
                                visible: page.batchMode
                                Layout.fillWidth: true
                                leftPadding: metrics.gap
                                rightPadding: metrics.gap
                                topPadding: listing.tabular ? 4 : metrics.gap
                                bottomPadding: topPadding + 1
                                background: Rectangle {
                                    color: metrics.surface
                                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: metrics.border }
                                }
                                contentItem: ColumnLayout {
                                    spacing: metrics.gap
                                    GridLayout {
                                        Layout.fillWidth: true
                                        id: batchHeader
                                        readonly property bool compact: !listing.tabular
                                        columns: compact ? 2 : 7
                                        columnSpacing: metrics.gap
                                        rowSpacing: metrics.gap

                                        Repeater {
                                            model: [
                                                ["编号", batchCell.modelData.taskNo || "—"],
                                                ["型号", batchCell.modelData.model || "—"],
                                                ["工位数量", batchCell.modelData.stationCount],
                                                ["开始时间", batchCell.modelData.started || "—"],
                                                ["结束时间", page.batchState(batchCell.modelData) === "执行中"
                                                    ? "—" : (batchCell.modelData.finished || "—")]
                                            ]
                                            delegate: Label {
                                                required property var modelData
                                                required property int index
                                                Layout.fillWidth: true
                                                Layout.minimumWidth: 0
                                                Layout.preferredWidth: [170, 150, 65, 144, 144][index]
                                                text: (batchHeader.compact ? modelData[0] + " " : "") + modelData[1]
                                                color: metrics.text
                                                font.bold: index === 0
                                                wrapMode: batchHeader.compact ? Text.WrapAnywhere : Text.NoWrap
                                                elide: index === 0 ? Text.ElideMiddle : Text.ElideRight
                                                ToolTip.visible: truncated && cellHover.hovered
                                                ToolTip.text: text
                                                HoverHandler { id: cellHover }
                                            }
                                        }
                                        Item {
                                            Layout.fillWidth: true
                                            Layout.minimumWidth: 0
                                            Layout.preferredWidth: 72
                                            implicitHeight: batchBadge.implicitHeight
                                            ResultBadge {
                                                id: batchBadge
                                                touchMode: page.touchMode
                                                text: page.batchState(batchCell.modelData)
                                                tone: text === "已完成" ? "pass" : text === "执行中" ? "active" : "neutral"
                                            }
                                        }
                                        GridLayout {
                                            Layout.alignment: Qt.AlignRight
                                            Layout.columnSpan: batchHeader.compact ? 2 : 1
                                            Layout.preferredWidth: batchHeader.compact ? implicitWidth : listing.actionsWidth
                                            columns: (listing.tabular && listing.wrapTouchActions) || batchCell.width < 560 ? 2 : 4
                                            columnSpacing: metrics.controlSpacing
                                            rowSpacing: metrics.controlSpacing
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
                                                text: batchCell.modelData.caseName && batchCell.modelData.caseName.includes("老化")
                                                      ? "续试" : "整批重试"
                                                icon.source: text === "续试" ? "../icons/action-start.svg" : "../icons/action-reset.svg"
                                                enabled: page.operationsAllowed && !page.archiveBusy && !batchCell.modelData.archived && batchCell.modelData.pending === 0
                                                onClicked: page.batchRetryRequested(batchCell.modelData.representativeId)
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
                                    GridLayout {
                                        visible: listing.tabular && Boolean(page.expandedBatches[batchCell.modelData.id])
                                        Layout.fillWidth: true
                                        Layout.leftMargin: 2 * metrics.gap
                                        Layout.rightMargin: metrics.gap
                                        columns: 5
                                        uniformCellWidths: true
                                        columnSpacing: metrics.gap
                                        Repeater {
                                            model: ["工位", "编号", "状态", "轮询次数", "操作"]
                                            delegate: Label {
                                                required property string modelData
                                                Layout.fillWidth: true
                                                text: modelData
                                                color: metrics.secondaryText
                                                font.bold: true
                                            }
                                        }
                                    }
                                    Repeater {
                                        model: page.expandedBatches[batchCell.modelData.id] ? batchCell.modelData.children : []
                                        delegate: SubReportCard {
                                            required property var modelData
                                            reportData: modelData
                                            tabular: listing.tabular
                                            Layout.leftMargin: metrics.gap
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
