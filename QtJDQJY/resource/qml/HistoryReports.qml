// 作者 Liangjie，2026-11-26。校验报告使用纵向列表，保留原有查询与导出服务。
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Relay.Ui 1.0
import "common"

Rectangle {
    id: page
    property bool touchMode: false
    property string reportFilter: ""
    property string batchFilter: ""
    property string fromFilter: ""
    property string toFilter: ""
    property string modelFilter: ""
    property string resultFilter: ""
    property var models: []
    property var reports: []
    property int currentPage: 1
    property int pageCount: 1
    property int totalCount: 0
    property string feedback: ""
    readonly property bool split: width >= (touchMode ? 1000 : 880)
    property Item focusedFilter
    signal searchRequested()
    signal resetRequested()
    signal pageRequested(int page)
    signal detailsRequested(string id)
    signal exportRequested(string id, url path)
    signal deleteConfirmed(string id)
    UiMetrics { id: metrics; touch: page.touchMode }
    KeyboardAvoidance {
        id: keyboard
        target: page
        enabled: page.visible && (page.split || filterToggle.checked) && Boolean(page.focusedFilter?.activeFocus)
        onInsetChanged: Qt.callLater(page.revealFilter)
    }
    color: metrics.surface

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
        id: confirmDelete
        touchMode: page.touchMode
        property var report: null
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(420, page.width - 24)
        title: "删除报告"
        modal: true
        confirmText: "删除"
        destructive: true
        onAccepted: if (report) page.deleteConfirmed(report.id)
        contentItem: Label {
            wrapMode: Text.Wrap
            text: confirmDelete.report
                  ? "确定删除 " + (confirmDelete.report.reportNo || confirmDelete.report.taskNo)
                    + "？测量记录和判定规则快照也会删除，操作不可恢复。"
                  : ""
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: metrics.gap
        anchors.bottomMargin: metrics.gap + keyboard.inset
        spacing: metrics.gap

        IndustrialButton {
            id: filterToggle
            Layout.alignment: Qt.AlignRight
            touchMode: page.touchMode
            visible: !page.split
            text: checked ? "收起筛选" : "展开筛选"
            checkable: true
        }

        GridLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            columns: page.split ? 2 : 1
            columnSpacing: metrics.gap
            rowSpacing: metrics.gap

            ScrollView {
                id: filterScroll
                objectName: "reportFilters"
                visible: page.split || filterToggle.checked
                Layout.fillWidth: true
                Layout.fillHeight: page.split
                Layout.minimumWidth: 0
                Layout.preferredWidth: page.split ? page.width * 0.37 : -1
                Layout.preferredHeight: page.split ? -1 : Math.min(contentHeight, Math.max(100, page.height * 0.40))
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

                    FilterLabel { text: "报告编号 / DUT" }
                    FilterField {
                        text: page.reportFilter
                        onTextEdited: page.reportFilter = text
                        Accessible.name: "报告编号 / DUT"
                    }
                    FilterLabel { text: "批次号" }
                    FilterField {
                        text: page.batchFilter
                        onTextEdited: page.batchFilter = text
                        Accessible.name: "批次号"
                    }
                    FilterLabel { text: "型号" }
                    Picker {
                        Accessible.name: "型号"
                        model: page.models
                        valueRole: "code"
                        currentIndex: Math.max(0, indexOfValue(page.modelFilter))
                        onActivated: page.modelFilter = currentValue
                    }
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

                    GridLayout {
                        Layout.fillWidth: true
                        columns: width >= (page.touchMode ? 300 : 240) ? 2 : 1
                        uniformCellWidths: true
                        columnSpacing: metrics.gap
                        rowSpacing: metrics.gap
                        Repeater {
                            model: ["起始日期", "结束日期"]
                            delegate: ColumnLayout {
                                id: date
                                required property int index
                                required property string modelData
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 3
                                FilterLabel { text: date.modelData }
                                FilterField {
                                    text: date.index === 0 ? page.fromFilter : page.toFilter
                                    placeholderText: "YYYY-MM-DD"
                                    Accessible.name: date.modelData
                                    onTextEdited: {
                                        if (date.index === 0)
                                            page.fromFilter = text
                                        else
                                            page.toFilter = text
                                    }
                                }
                            }
                        }
                    }
                    RowLayout {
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
                }
            }

            IndustrialSurface {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 0
                Layout.preferredWidth: page.split ? page.width * 0.63 : -1
                touchMode: page.touchMode
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: metrics.gap
                    spacing: metrics.gap

                    Label {
                        text: "报告列表（" + page.totalCount + " 条）"
                        color: metrics.accent
                        font.pixelSize: metrics.titleSize
                        font.bold: true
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
                        model: page.reports
                        header: Label {
                            width: listing.width
                            visible: listing.count === 0
                            height: visible ? implicitHeight : 0
                            text: "暂无符合条件的报告"
                            horizontalAlignment: Text.AlignHCenter
                            color: metrics.secondaryText
                            padding: metrics.gap
                        }
                        delegate: Frame {
                            id: row
                            required property var modelData
                            width: listing.width
                            padding: metrics.gap
                            background: IndustrialSurface { touchMode: page.touchMode }
                            contentItem: ColumnLayout {
                                spacing: metrics.gap
                                RowLayout {
                                    Layout.fillWidth: true
                                    Label {
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        text: "报告编号 " + (row.modelData.reportNo || row.modelData.taskNo || "—")
                                        color: metrics.text
                                        font.pixelSize: metrics.titleSize
                                        font.bold: true
                                        wrapMode: Text.WrapAnywhere
                                    }
                                    ResultBadge {
                                        touchMode: page.touchMode
                                        tone: row.modelData.result === "PASS" ? "pass"
                                            : row.modelData.result === "FAIL" ? "fail" : "neutral"
                                        text: ({"PASS":"通过", "FAIL":"未通过", "ABORTED":"中止", "PENDING":"未判定"})[row.modelData.result] || "未判定"
                                    }
                                }
                                CardRow { label: "批次"; value: row.modelData.taskNo || "—" }
                                CardRow { label: "型号 / 案例"; value: (row.modelData.model || "—") + " / " + (row.modelData.caseName || "—") }
                                CardRow { label: "DUT SN"; value: row.modelData.serial || "—" }
                                CardRow {
                                    label: "校验时间"
                                    value: (row.modelData.started || "—") + "  →  " + (row.modelData.finished || "—")
                                }
                                CardRow {
                                    label: "执行记录"
                                    value: row.modelData.result === "ABORTED" ? "已中止"
                                        : row.modelData.finished ? "已完成" : "未结束"
                                }
                                RowLayout {
                                    Layout.alignment: Qt.AlignRight
                                    ReportAction {
                                        text: "详情"
                                        icon.source: "../icons/action-view.svg"
                                        onClicked: page.detailsRequested(row.modelData.id)
                                    }
                                    ReportAction {
                                        text: "PDF"
                                        Accessible.name: "导出 PDF"
                                        icon.source: "../icons/action-export.svg"
                                        onClicked: {
                                            const recordId = row.modelData.id
                                            const selected = IndustrialFilePicker.choose(page, IndustrialFilePicker.SaveFile,
                                                                                         "导出报告", row.modelData.suggestedFile,
                                                                                         "PDF (*.pdf)", "pdf")
                                            if (String(selected).length > 0)
                                                page.exportRequested(recordId, selected)
                                        }
                                    }
                                    ReportAction {
                                        text: "删除"
                                        palette.buttonText: metrics.error
                                        icon.source: "../icons/action-delete.svg"
                                        onClicked: {
                                            confirmDelete.report = row.modelData
                                            confirmDelete.open()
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
        RowLayout {
            Layout.fillWidth: true
            visible: page.pageCount > 1
            IndustrialButton {
                touchMode: page.touchMode
                text: "上一页"
                Layout.minimumHeight: metrics.controlHeight
                enabled: page.currentPage > 1
                onClicked: page.pageRequested(page.currentPage - 1)
            }
            Label {
                Layout.fillWidth: true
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
