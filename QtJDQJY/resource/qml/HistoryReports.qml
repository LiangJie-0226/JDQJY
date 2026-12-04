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
                            Layout.fillWidth: true
                            padding: metrics.gap
                            background: IndustrialSurface { touchMode: page.touchMode }
                            contentItem: ColumnLayout {
                                spacing: metrics.gap
                                RowLayout {
                                    Layout.fillWidth: true
                                    Label {
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        text: "工位 " + (row.reportData.slot || "—") + " · 报告编号 " + (row.reportData.reportNo || row.reportData.taskNo || "—")
                                        color: metrics.text
                                        font.pixelSize: metrics.titleSize
                                        font.bold: true
                                        wrapMode: Text.WrapAnywhere
                                    }
                                    ResultBadge {
                                        touchMode: page.touchMode
                                        text: page.reportState(row.reportData)
                                        tone: text === "已完成" ? "pass" : text === "试验中" ? "active" : "neutral"
                                    }
                                }
                                // 字段两列排布，一张子报告卡的高度约为原先的一半。
                                GridLayout {
                                    id: detailGrid
                                    Layout.fillWidth: true
                                    columns: row.width >= 560 ? 2 : 1
                                    uniformCellWidths: true
                                    columnSpacing: 2 * metrics.gap
                                    CardRow { label: "继电器型号"; value: row.reportData.model || "—" }
                                    CardRow { label: "序列号"; value: row.reportData.serial || "—" }
                                    CardRow { label: "轮次"; value: row.reportData.cycles ? row.reportData.cycles + " 轮" : "—" }
                                    // 展开的工位已在主任务卡片里显示批次号，这里不再重复。
                                    CardRow {
                                        visible: !page.batchMode
                                        Layout.columnSpan: detailGrid.columns
                                        label: "批次"
                                        value: row.reportData.taskNo || "—"
                                    }
                                    CardRow {
                                        Layout.columnSpan: detailGrid.columns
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
        enabled: page.visible && filterToggle.checked && Boolean(page.focusedFilter?.activeFocus)
        onInsetChanged: Qt.callLater(page.revealFilter)
    }
    color: metrics.surface
    function batchState(batch) {
        if (batch.archived)
            return "已归档"
        if (batch.calibStatus === "RUNNING" || batch.calibStatus === "PENDING")
            return "试验中"
        const children = batch.children || []
        return batch.calibStatus === "COMPLETED" && children.length > 0
               && children.every(report => reportState(report) === "已完成") ? "已完成" : "未完成"
    }

    function reportState(report) {
        if (report.result === "PENDING" && (report.calibStatus === "RUNNING" || report.calibStatus === "PENDING"))
            return "试验中"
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

    function revealFilter() {
        if (focusedFilter?.activeFocus)
            keyboard.reveal(focusedFilter, filterScroll.contentItem as Flickable)
    }

    component FilterField: IndustrialTextField {
        id: filter
        touchMode: page.touchMode
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredHeight: metrics.controlHeight
        Layout.alignment: Qt.AlignBottom
        onAccepted: {
            Qt.inputMethod.hide()
            page.searchRequested()
        }
        onActiveFocusChanged: {
            if (activeFocus) {
                page.focusedFilter = filter
                Qt.callLater(page.revealFilter)
            }
        }
    }

    component FilterLabel: Label {
        color: metrics.secondaryText
        font.pixelSize: metrics.bodySize
    }

    component Picker: IndustrialComboBox {
        touchMode: page.touchMode
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredHeight: metrics.controlHeight
        textRole: "label"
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
            columns: 1
            columnSpacing: metrics.gap
            rowSpacing: metrics.gap

            IndustrialButton {
                id: filterToggle
                objectName: "reportFilterToggle"
                touchMode: page.touchMode
                text: checked ? "收起查询" : "展开查询"
                icon.source: page.outlineIcon(checked ? "M6 15l6-6 6 6" : "M6 9l6 6 6-6")
                checkable: true
            }

            ScrollView {
                id: filterScroll
                onHeightChanged: Qt.callLater(page.revealFilter)
                onContentHeightChanged: Qt.callLater(page.revealFilter)
                objectName: "reportFilters"
                visible: filterToggle.checked
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredHeight: Math.min(contentHeight,
                    Math.max(metrics.controlHeight, (page.height - keyboard.inset) * 0.40))
                contentWidth: availableWidth
                clip: true
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

                IndustrialPanel {
                    width: filterScroll.availableWidth
                    touchMode: page.touchMode
                    Label {
                        text: "报告查询"
                        color: metrics.accent
                        font.pixelSize: metrics.titleSize
                        font.bold: true
                    }

                    // 筛选字段随宽度重排，操作按钮固定在滚动区外。
                    GridLayout {
                        id: filterGrid
                        Layout.fillWidth: true
                        columns: width >= 520 ? 3 : width >= (page.touchMode ? 290 : 250) ? 2 : 1
                        uniformCellWidths: true
                        columnSpacing: metrics.gap
                        rowSpacing: metrics.gap

                        component FilterCell: ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            spacing: 3
                        }
                        FilterCell {
                            FilterLabel { text: "报告编号 / DUT" }
                            FilterField {
                                text: page.reportFilter
                                onTextEdited: page.reportFilter = text
                                Accessible.name: "报告编号 / DUT"
                            }
                        }
                        FilterCell {
                            FilterLabel { text: "批次号" }
                            FilterField {
                                text: page.batchFilter
                                onTextEdited: page.batchFilter = text
                                Accessible.name: "批次号"
                            }
                        }
                        FilterCell {
                            FilterLabel { text: "型号" }
                            Picker {
                                Accessible.name: "型号"
                                model: page.models
                                valueRole: "code"
                                currentIndex: Math.max(0, indexOfValue(page.modelFilter))
                                onActivated: page.modelFilter = currentValue
                            }
                        }
                        FilterCell {
                            FilterLabel { text: "结果" }
                            Picker {
                                Accessible.name: "结果"
                                model: [
                                    { label: "全部结果", code: "" },
                                    { label: "通过", code: "PASS" },
                                    { label: "未通过", code: "FAIL" },
                                    { label: "中止", code: "ABORTED" },
                                    { label: "未判定", code: "PENDING" }
                                ]
                                valueRole: "code"
                                currentIndex: Math.max(0, indexOfValue(page.resultFilter))
                                onActivated: page.resultFilter = currentValue
                            }
                        }
                        FilterCell {
                            FilterLabel { text: "起始日期" }
                            FilterField {
                                text: page.fromFilter
                                placeholderText: "YYYY-MM-DD"
                                Accessible.name: "起始日期"
                                onTextEdited: page.fromFilter = text
                            }
                        }
                        FilterCell {
                            FilterLabel { text: "结束日期" }
                            FilterField {
                                text: page.toFilter
                                placeholderText: "YYYY-MM-DD"
                                Accessible.name: "结束日期"
                                onTextEdited: page.toFilter = text
                            }
                        }
                    }
                }
            }

            RowLayout {
                visible: filterToggle.checked
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignRight
                spacing: metrics.gap
                ReportAction {
                    primary: true
                    text: "查询"
                    icon.source: page.outlineIcon("M10 17a7 7 0 1 0 0-14 7 7 0 0 0 0 14m5-2 5 5")
                    onClicked: { Qt.inputMethod.hide(); page.searchRequested() }
                }
                ReportAction {
                    text: "重置"
                    icon.source: page.outlineIcon("M4 5v6h6M4 11a8 8 0 1 1 2 7")
                    onClicked: { Qt.inputMethod.hide(); page.resetRequested() }
                }
            }

            IndustrialSurface {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 0
                touchMode: page.touchMode
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: metrics.gap
                    spacing: metrics.gap

                    // 列表标题与归档入口。
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: metrics.gap
                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: (page.batchMode ? "试验记录（" : "报告列表（") + page.totalCount + " 条）"
                            color: metrics.accent
                            font.pixelSize: metrics.titleSize
                            font.bold: true
                            elide: Text.ElideRight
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
                    ListView {
                        id: listing
                        objectName: "reportListing"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: metrics.gap
                        onModelChanged: positionViewAtBeginning()
                        ScrollBar.vertical: ScrollBar {}
                        model: page.batchMode ? page.batches : page.reports
                        header: Label {
                            width: listing.width
                            visible: listing.count === 0
                            height: visible ? implicitHeight : 0
                            text: "暂无符合条件的报告"
                            horizontalAlignment: Text.AlignHCenter
                            color: metrics.secondaryText
                            padding: metrics.gap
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
                                padding: metrics.gap
                                background: IndustrialSurface { touchMode: page.touchMode }
                                contentItem: ColumnLayout {
                                    spacing: metrics.gap
                                    GridLayout {
                                        Layout.fillWidth: true
                                        id: batchHeader
                                        readonly property bool compact: batchCell.width < (page.touchMode ? 1120 : 1050)
                                        columns: compact ? 2 : 4
                                        columnSpacing: metrics.gap
                                        rowSpacing: metrics.gap

                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            Layout.minimumWidth: 0
                                            spacing: 2
                                            Label {
                                                Layout.fillWidth: true
                                                text: (batchCell.modelData.caseName || "继电器试验")
                                                      + " · " + batchCell.modelData.stationCount + " 工位"
                                                color: metrics.text
                                                font.bold: true
                                                font.pixelSize: metrics.titleSize
                                                wrapMode: Text.Wrap
                                            }
                                            Label {
                                                Layout.fillWidth: true
                                                text: "任务编号 " + (batchCell.modelData.taskNo || "—")
                                                color: metrics.secondaryText
                                                font.pixelSize: metrics.captionSize
                                                wrapMode: Text.WrapAnywhere
                                            }
                                        }
                                        ResultBadge {
                                            touchMode: page.touchMode
                                            text: page.batchState(batchCell.modelData)
                                            tone: text === "已完成" ? "pass" : text === "试验中" ? "active" : "neutral"
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            Layout.minimumWidth: 0
                                            Layout.columnSpan: batchHeader.compact ? 2 : 1
                                            text: (batchCell.modelData.started || "—")
                                                  + (batchCell.modelData.finished ? "  →  " + batchCell.modelData.finished : "")
                                            wrapMode: Text.Wrap
                                            color: metrics.secondaryText
                                            font.pixelSize: metrics.captionSize
                                        }
                                        GridLayout {
                                            Layout.alignment: Qt.AlignRight
                                            Layout.columnSpan: batchHeader.compact ? 2 : 1
                                            columns: batchCell.width < (page.touchMode ? 520 : 430) ? 2 : 4
                                            columnSpacing: metrics.controlSpacing
                                            rowSpacing: metrics.controlSpacing
                                            ReportAction {
                                                objectName: "expandBatchButton"
                                                text: page.expandedBatches[batchCell.modelData.id] ? "收起" : "展开"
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
                                                palette.buttonText: metrics.error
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
                                    Repeater {
                                        model: page.expandedBatches[batchCell.modelData.id] ? batchCell.modelData.children : []
                                        delegate: SubReportCard {
                                            required property var modelData
                                            reportData: modelData
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            visible: text.length > 0
            wrapMode: Text.WrapAnywhere
            text: page.feedback
            color: metrics.secondaryText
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
                Layout.minimumHeight: metrics.controlHeight
                enabled: page.currentPage < page.pageCount
                onClicked: page.pageRequested(page.currentPage + 1)
            }
        }
    }
}
