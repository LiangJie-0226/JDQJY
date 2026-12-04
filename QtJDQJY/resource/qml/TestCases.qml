// 作者 Liangjie，2026-11-26。案例列表适配触摸屏并保留 XML 文件操作。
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
    property url downloadFolder
    property alias keyword: searchBox.text
    readonly property int statusFilter: [ -1, 1, 0 ][statusPicker.currentIndex] ?? -1
    property var cases: []
    property int selectedId: -1
    property bool editing: false
    property bool previewOpen: false
    property url pendingXml
    property bool clearXml: false
    readonly property var selectedCase: cases.find(entry => entry.caseId === selectedId)
    // 小屏使用现有的列表/编辑切换，并在软键盘打开时释放横向空间。
    readonly property bool split: metrics.canSplit(workspace.width, workspace.height) && !Qt.inputMethod.visible
    property int currentPage: 1
    property int pageCount: 1
    property int totalCount: 0
    property string feedback: ""
    signal searchRequested()
    signal pageRequested(int page)
    signal saveEditRequested(int id)
    signal deleteConfirmed(int id)
    signal exportRequested(int id, url path)
    signal importRequested(int id, url path)
    UiMetrics { id: metrics; touch: page.touchMode }
    KeyboardAvoidance {
        id: keyboard
        target: page
        enabled: page.visible && searchBox.activeFocus
    }

    function submitSearch() {
        Qt.inputMethod.hide()
        searchRequested()
    }
    color: metrics.surface
    function actionIcon(path) {
        return "data:image/svg+xml," + encodeURIComponent(
            '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24">'
            + '<path d="' + path + '" fill="none" stroke="black" stroke-width="2"'
            + ' stroke-linecap="round" stroke-linejoin="round"/></svg>')
    }

    component Action: IndustrialButton {
        touchMode: page.touchMode
        Layout.minimumHeight: metrics.controlHeight
        font.pixelSize: metrics.bodySize
    }
    component TextLine: Label {
        Layout.fillWidth: true
        color: metrics.text
        font.pixelSize: metrics.bodySize
        wrapMode: Text.WrapAnywhere
    }
    function downloadXml(caseId, initial) {
        const selected = IndustrialFilePicker.choose(page, IndustrialFilePicker.SaveFile,
                                                     "下载 XML", initial, "XML 文件 (*.xml)", "xml")
        if (String(selected).length > 0)
            page.exportRequested(caseId, selected)
    }
    function importXml(caseId) {
        const selected = IndustrialFilePicker.choose(page, IndustrialFilePicker.OpenFile,
                                                     "导入 XML", "", "XML 文件 (*.xml)", "")
        if (String(selected).length > 0)
            page.importRequested(caseId, selected)
    }
    ActionDialog {
        id: deletion
        touchMode: page.touchMode
        property var selectedCase
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(420, page.width - 24)
        title: "删除案例"
        modal: true
        confirmText: "删除"
        destructive: true
        onAccepted: if (selectedCase) page.deleteConfirmed(selectedCase.caseId)
        contentItem: Label {
            text: deletion.selectedCase ? "确定删除案例「" + deletion.selectedCase.name + "」？此操作不可撤销。" : ""
            wrapMode: Text.WrapAnywhere
        }
    }

    function beginEdit(id) {
        selectedId = id
        editing = true
        loadEditor()
    }
    function loadEditor() {
        const current = selectedCase
        editor.caseName = current?.name || ""
        editor.version = current?.version || "1.0"
        editor.description = current?.description || ""
        editor.scope = current?.scope || ""
        editor.enabledCase = current ? current.enabledCase : true
        editor.xmlName = current?.fileName || ""
        editor.errorText = ""
        pendingXml = ""
        clearXml = false
    }
    onCasesChanged: {
        if (!editing && !selectedCase) {
            previewOpen = false
            selectedId = cases[0]?.caseId ?? -1
        }
    }
    onSelectedCaseChanged: if (!editing) loadEditor()
    onEditingChanged: if (!editing) {
        previewOpen = false
        if (!selectedCase)
            selectedId = cases[0]?.caseId ?? -1
        loadEditor()
    }

    GridLayout {
        id: workspace
        anchors.fill: parent
        anchors.margins: metrics.gap
        anchors.bottomMargin: metrics.gap + keyboard.inset
        columns: page.split ? 2 : 1
        readonly property int listWidth: Math.round(Math.max(280, (width - columnSpacing) * 0.26))
        columnSpacing: metrics.gap
        rowSpacing: metrics.gap
        IndustrialSurface {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: page.split ? workspace.listWidth : 0
            Layout.preferredWidth: page.split ? workspace.listWidth : -1
            Layout.maximumWidth: page.split ? workspace.listWidth : Infinity
            // 短屏先给列表完整高度，详情按需打开，避免筛选栏把列表挤到只剩一行。
            visible: page.split || (!page.editing && !page.previewOpen)
            touchMode: page.touchMode
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: metrics.gap
                spacing: metrics.gap
                RowLayout {
                    Layout.fillWidth: true
                    TextLine { text: "案例列表"; font.bold: true; font.pixelSize: metrics.titleSize }
                    Label { text: "（" + page.totalCount + " 条）"; color: metrics.secondaryText; font.pixelSize: metrics.captionSize }
                    Action {
                        text: "新增案例"
                        icon.source: page.actionIcon("M12 5v14M5 12h14")
                        enabled: page.operationsAllowed && !page.editing
                        onClicked: page.beginEdit(-1)
                    }
                }
                GridLayout {
                    Layout.fillWidth: true
                    columns: page.split ? 2 : 3
                    columnSpacing: metrics.controlSpacing
                    rowSpacing: metrics.controlSpacing
                    IndustrialTextField {
                        id: searchBox
                        touchMode: page.touchMode
                        Layout.row: 0
                        Layout.column: 0
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        Layout.preferredHeight: metrics.controlHeight
                        placeholderText: "搜索案例"
                        enabled: !page.editing
                        onAccepted: page.submitSearch()
                    }
                    IndustrialComboBox {
                        id: statusPicker
                        touchMode: page.touchMode
                        Layout.row: page.split ? 1 : 0
                        Layout.column: page.split ? 0 : 1
                        Layout.columnSpan: page.split ? 2 : 1
                        Layout.minimumWidth: 0
                        Layout.preferredWidth: metrics.bodySize * 9
                        Layout.fillWidth: page.split
                        Accessible.name: "案例状态"
                        model: ["全部状态", "启用", "停用"]
                        enabled: !page.editing
                        onActivated: page.searchRequested()
                    }
                    Action {
                        Layout.row: 0
                        Layout.column: page.split ? 1 : 2
                        text: "查询"
                        display: AbstractButton.IconOnly
                        ToolTip.visible: hovered
                        ToolTip.text: text
                        icon.source: page.actionIcon("M10 17a7 7 0 1 0 0-14 7 7 0 0 0 0 14m5-2 5 5")
                        enabled: !page.editing
                        onClicked: page.submitSearch()
                    }
                }
                RowLayout {
                    Layout.alignment: Qt.AlignRight
                    spacing: metrics.gap
                    Action { text: "导入 XML"; icon.source: page.actionIcon("M12 16V4m-5 5 5-5 5 5M4 16v4h16v-4"); enabled: page.operationsAllowed && !page.editing; onClicked: page.importXml(-1) }
                    Action {
                        text: "下载模板"; enabled: page.operationsAllowed
                        icon.source: "../icons/action-export.svg"
                        onClicked: page.downloadXml(-1, String(page.downloadFolder).replace(/\/$/, "") + "/测试案例模板.xml")
                    }
                }
                ListView {
                    id: listing
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumHeight: metrics.controlHeight
                    clip: true
                    spacing: 0
                    model: page.cases
                    ScrollBar.vertical: ScrollBar {}
                    delegate: ItemDelegate {
                        id: entry
                        required property var modelData
                        width: listing.width
                        padding: 8
                        highlighted: page.selectedId === modelData.caseId
                        enabled: !page.editing
                        onClicked: {
                            page.selectedId = modelData.caseId
                            page.previewOpen = true
                        }
                        background: Rectangle {
                            color: entry.highlighted ? (metrics.dark ? "#293a5e" : "#e0effd") : metrics.surface
                            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: metrics.border }
                            Rectangle { visible: entry.highlighted; width: 3; height: parent.height; color: metrics.accent }
                        }
                        implicitHeight: Math.max(metrics.controlHeight, implicitContentHeight + topPadding + bottomPadding)
                        contentItem: RowLayout {
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 3
                                TextLine { text: entry.modelData.name; font.bold: true; wrapMode: Text.NoWrap; elide: Text.ElideRight }
                                TextLine {
                                    text: "v" + entry.modelData.version + " · " + (entry.modelData.linked || "未关联型号")
                                    color: metrics.secondaryText
                                    wrapMode: Text.NoWrap
                                    elide: Text.ElideRight
                                }
                                Label {
                                    text: entry.modelData.enabledCase ? "● 启用" : "● 停用"
                                    color: entry.modelData.enabledCase ? metrics.success : metrics.secondaryText
                                    font.pixelSize: metrics.captionSize
                                    leftPadding: 6
                                    rightPadding: 6
                                    background: Rectangle { color: "transparent"; radius: 8; border.color: parent.color }
                                }
                            }
                            Action {
                                display: page.touchMode || !page.split ? AbstractButton.TextBesideIcon : AbstractButton.IconOnly
                                text: "编辑"; enabled: page.operationsAllowed
                                Accessible.name: "编辑案例"
                                ToolTip.visible: hovered
                                ToolTip.text: "编辑案例"
                                icon.source: "../icons/action-edit.svg"
                                onClicked: page.beginEdit(entry.modelData.caseId)
                            }
                            Action {
                                display: page.touchMode || !page.split ? AbstractButton.TextBesideIcon : AbstractButton.IconOnly
                                text: "删除"
                                Accessible.name: "删除案例"
                                ToolTip.visible: hovered
                                ToolTip.text: "删除案例"
                                enabled: page.operationsAllowed
                                icon.source: "../icons/action-delete.svg"
                                icon.color: metrics.error
                                onClicked: { deletion.selectedCase = entry.modelData; deletion.open() }
                            }
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: page.pageCount > 1
                    Action { text: "上一页"; enabled: !page.editing && page.currentPage > 1; onClicked: page.pageRequested(page.currentPage - 1) }
                    TextLine { text: page.currentPage + " / " + page.pageCount; horizontalAlignment: Text.AlignHCenter }
                    Action { text: "下一页"; enabled: !page.editing && page.currentPage < page.pageCount; onClicked: page.pageRequested(page.currentPage + 1) }
                }
                TextLine { text: page.feedback; visible: text.length > 0; color: metrics.secondaryText }
            }
        }

        IndustrialSurface {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: 0
            visible: page.split || page.editing || page.previewOpen
            touchMode: page.touchMode
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 2
                Action {
                    text: "返回案例列表"
                    visible: !page.split && !page.editing
                    onClicked: page.previewOpen = false
                }
                TestCaseEditor {
                    id: editor
                    objectName: "inlineCaseEditor"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    visible: page.editing || Boolean(page.selectedCase)
                    touchMode: page.touchMode
                    editing: page.editing
                    previewActionsEnabled: page.operationsAllowed && Boolean(page.selectedCase)
                    onDownloadRequested: page.downloadXml(page.selectedId, page.selectedCase.suggestedFile)
                    onEditRequested: page.beginEdit(page.selectedId)
                    executionMode: page.selectedCase?.executionMode || ""
                    executionVoltage: page.selectedCase?.executionVoltage || ""
                    stepUp: page.selectedCase?.stepUp ?? false
                    heading: page.editing ? (page.selectedId < 0 ? "新增案例" : "编辑案例")
                                          : "案例预览 · " + (page.selectedCase?.name || "")
                    onSaveRequested: page.saveEditRequested(page.selectedId)
                    onCancelRequested: page.editing = false
                    onXmlSelected: path => {
                        page.pendingXml = path
                        page.clearXml = false
                        xmlName = String(path).split("/").pop()
                    }
                    onClearRequested: {
                        page.pendingXml = ""
                        page.clearXml = true
                        xmlName = ""
                    }
                    Component.onCompleted: page.loadEditor()
                }
                TextLine {
                    Layout.fillHeight: true
                    visible: !editor.visible
                    text: "暂无可预览案例"
                }
            }
        }
    }
}
