// 作者 Liangjie，2026-11-26。型号管理使用可换行的筛选区和纵向列表。
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "common"

Rectangle {
    id: page
    property bool operationsAllowed: true
    property bool touchMode: false
    property bool editorOpen: false
    property string editorTitle: ""
    property int selectedModelId: -1
    readonly property var selectedModel: {
        for (let i = 0; i < models.length; ++i) {
            if (models[i].modelId === selectedModelId)
                return models[i]
        }
        return null
    }
    readonly property bool compact: metrics.compactViewport(width, height)
    // 缩放窗口或打开软键盘时重新判断，不让编辑表单挤入过窄的侧栏。
    readonly property bool splitView: metrics.canSplit(workspace.width, workspace.height) && !Qt.inputMethod.visible
    readonly property Item editorItem: inlineEditor.item
    readonly property Item previewItem: previewLoader.item
    property int currentSection: 0
    property alias keyword: searchBox.text
    readonly property string voltageFilter: voltage.currentIndex > 0 ? voltage.currentText : ""
    readonly property int contactFilter: contacts.currentIndex
    property var models: []
    property int currentPage: 1
    property int pageCount: 1
    property int totalCount: 0
    property string feedback: ""
    signal searchRequested()
    signal pageRequested(int page)
    signal addRequested()
    signal editRequested(int id)
    signal previewRequested(int id)
    signal deleteConfirmed(int id)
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
    function selectFirstModel() {
        if (!visible || editorOpen || selectedModel)
            return
        selectedModelId = models.length ? models[0].modelId : -1
    }
    onVisibleChanged: {
        if (visible)
            Qt.callLater(selectFirstModel)
    }
    onModelsChanged: Qt.callLater(selectFirstModel)
    onEditorOpenChanged: {
        if (!editorOpen)
            Qt.callLater(selectFirstModel)
    }
    onSelectedModelChanged: Qt.callLater(refreshPreview)
    function refreshPreview() {
        if (!editorOpen && previewItem && selectedModel)
            previewRequested(selectedModelId)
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
        implicitHeight: page.compact && page.touchMode ? 44 : metrics.controlHeight
        Layout.minimumHeight: implicitHeight
        font.pixelSize: metrics.bodySize
    }
    component FilterPicker: IndustrialComboBox {
        touchMode: page.touchMode
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredHeight: page.compact && page.touchMode ? 44 : metrics.controlHeight
        onActivated: page.searchRequested()
    }
    component TextLine: Label {
        Layout.fillWidth: true
        color: metrics.text
        font.pixelSize: metrics.bodySize
        wrapMode: Text.WrapAnywhere
    }
    ActionDialog {
        id: deletion
        touchMode: page.touchMode
        property var selectedModel
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(420, page.width - 24)
        title: "删除型号"
        modal: true
        confirmText: "删除"
        destructive: true
        onAccepted: if (selectedModel) page.deleteConfirmed(selectedModel.modelId)
        contentItem: Label {
            text: deletion.selectedModel ? "确定删除型号「" + deletion.selectedModel.code + "」？关联指标和案例绑定也将删除，此操作不可撤销。" : ""
            wrapMode: Text.WrapAnywhere
        }
    }

    GridLayout {
        id: workspace
        anchors.fill: parent
        anchors.margins: metrics.gap
        columns: page.splitView ? 2 : 1
        columnSpacing: metrics.gap
        readonly property int listWidth: Math.round(Math.max(280, (width - columnSpacing) * 0.26))
        rowSpacing: metrics.gap
        IndustrialSurface {
            Layout.fillWidth: true
            Layout.fillHeight: true
            // 双栏时锁定列表宽度，避免右侧预览和编辑表单的尺寸差异移动分隔线。
            Layout.minimumWidth: page.splitView ? workspace.listWidth : 0
            Layout.preferredWidth: page.splitView ? workspace.listWidth : -1
            Layout.maximumWidth: page.splitView ? workspace.listWidth : Infinity
            Layout.preferredHeight: page.splitView || !page.selectedModel ? -1 : workspace.height * 0.42
            visible: !page.editorOpen || page.splitView
            touchMode: page.touchMode
            ColumnLayout {
            anchors.fill: parent
            anchors.margins: metrics.gap
            spacing: page.compact ? 6 : metrics.gap
            RowLayout {
                Layout.fillWidth: true
                TextLine { text: "型号列表"; font.pixelSize: metrics.titleSize; font.bold: true }
                Label { text: "（" + page.totalCount + " 条）"; color: metrics.secondaryText; font.pixelSize: metrics.captionSize }
                Action {
                    text: "新增型号"
                    icon.source: page.actionIcon("M12 5v14M5 12h14")
                    enabled: page.operationsAllowed && !page.editorOpen
                    onClicked: {
                        page.selectedModelId = -1
                        page.addRequested()
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                IndustrialTextField {
                    id: searchBox
                    touchMode: page.touchMode
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.preferredHeight: metrics.controlHeight
                    placeholderText: "搜索型号"
                    onAccepted: page.submitSearch()
                }
                Action {
                    text: "查询"
                    display: AbstractButton.IconOnly
                    icon.source: page.actionIcon("M10 17a7 7 0 1 0 0-14 7 7 0 0 0 0 14m5-2 5 5")
                    ToolTip.visible: hovered
                    ToolTip.text: text
                    onClicked: page.submitSearch()
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    spacing: 3
                    TextLine { text: "额定电压"; color: metrics.secondaryText; font.pixelSize: metrics.captionSize }
                    FilterPicker {
                        id: voltage
                        model: ["全部", "DC24V", "DC48V", "DC110V", "DC220V", "AC24V", "AC110V", "AC220V"]
                        Accessible.name: "筛选额定电压"
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    spacing: 3
                    TextLine { text: "触点"; color: metrics.secondaryText; font.pixelSize: metrics.captionSize }
                    FilterPicker {
                        id: contacts
                        model: ["全部", "1 对触点", "2 对触点", "3 对触点", "4 对触点",
                                "5 对触点", "6 对触点", "7 对触点", "8 对触点"]
                        Accessible.name: "筛选触点对数"
                    }
                }
            }
            ListView {
                id: listing
                objectName: "relayModelList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0
                clip: true
                model: page.models
                ScrollBar.vertical: ScrollBar {}
                delegate: Frame {
                    id: row
                    required property var modelData
                    width: listing.width
                    padding: page.touchMode ? metrics.gap : 6
                    readonly property bool picked: row.modelData.modelId === page.selectedModelId
                    background: Rectangle {
                        color: row.picked ? (metrics.dark ? "#293a5e" : "#e0effd") : metrics.surface
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: metrics.border }
                        Rectangle { visible: row.picked; width: 3; height: parent.height; color: metrics.accent }
                    }
                    TapHandler {
                        enabled: !page.editorOpen
                        onTapped: page.selectedModelId = row.modelData.modelId
                    }
                    contentItem: ColumnLayout {
                        width: row.availableWidth
                        RowLayout {
                            Layout.fillWidth: true
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 3
                                TextLine {
                                    text: row.modelData.code
                                    font.weight: Font.Medium
                                    wrapMode: Text.NoWrap
                                    elide: Text.ElideRight
                                    ToolTip.visible: codeHover.hovered && truncated
                                    ToolTip.text: text
                                    HoverHandler { id: codeHover }
                                }
                                TextLine {
                                    text: [row.modelData.manufacturer || row.modelData.name,
                                           row.modelData.voltage,
                                           row.modelData.contacts + " 对触点"].filter(Boolean).join(" · ")
                                    color: metrics.secondaryText
                                    font.pixelSize: metrics.captionSize
                                    wrapMode: Text.Wrap
                                }
                            }
                            Action {
                                text: "编辑"
                                enabled: page.operationsAllowed && !page.editorOpen
                                display: AbstractButton.IconOnly
                                Layout.preferredWidth: page.touchMode ? 48 : 32
                                icon.source: "../icons/action-edit.svg"
                                ToolTip.visible: hovered
                                ToolTip.text: text
                                onClicked: {
                                    page.selectedModelId = row.modelData.modelId
                                    page.editRequested(row.modelData.modelId)
                                }
                            }
                            Action {
                                text: "删除"
                                enabled: page.operationsAllowed && !page.editorOpen
                                display: AbstractButton.IconOnly
                                Layout.preferredWidth: page.touchMode ? 48 : 32
                                icon.source: "../icons/action-delete.svg"
                                icon.color: metrics.error
                                ToolTip.visible: hovered
                                ToolTip.text: text
                                onClicked: { deletion.selectedModel = row.modelData; deletion.open() }
                            }
                        }
                        TextLine {
                            visible: !row.modelData.active
                            text: "停用"
                            color: metrics.secondaryText
                        }
                    }
                }
            }
            TextLine {
                text: page.feedback || (page.totalCount === 0 ? "暂无继电器型号" : "")
                visible: text.length > 0
                color: metrics.secondaryText
            }
            RowLayout {
                Layout.fillWidth: true
                visible: page.pageCount > 1
                Action {
                    text: "上一页"
                    enabled: page.currentPage > 1
                    onClicked: page.pageRequested(page.currentPage - 1)
                }
                TextLine {
                    horizontalAlignment: Text.AlignHCenter
                    text: page.currentPage + " / " + page.pageCount + " · 共 " + page.totalCount + " 条"
                }
                Action {
                    text: "下一页"
                    enabled: page.currentPage < page.pageCount
                    onClicked: page.pageRequested(page.currentPage + 1)
                }
            }
            }
        }
        Loader {
            id: inlineEditor
            active: page.editorOpen
            visible: active
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: 0
            sourceComponent: RelayModelEditor {
                objectName: "relayModelInlineEditor"
                touchMode: page.touchMode
                heading: page.editorTitle
                Component.onCompleted: currentSection = page.currentSection
                onSectionChanged: index => page.currentSection = index
            }
        }
        Loader {
            id: previewLoader
            active: !page.editorOpen && Boolean(page.selectedModel)
            visible: active
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: 0
            Layout.preferredHeight: page.splitView ? -1 : workspace.height * 0.53
            onLoaded: page.refreshPreview()
            sourceComponent: RelayModelEditor {
                touchMode: page.touchMode
                readOnly: true
                heading: "型号预览 · " + (page.selectedModel?.code || "")
                Component.onCompleted: currentSection = page.currentSection
                onSectionChanged: index => page.currentSection = index
                onEditRequested: page.editRequested(page.selectedModelId)
            }
        }
    }
}
