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
    readonly property bool splitView: workspace.width > 880
        && workspace.height >= metrics.controlHeight * 6 + metrics.gap * 5 && !Qt.inputMethod.visible
    readonly property Item editorItem: inlineEditor.item
    readonly property Item previewItem: previewLoader.item
    property int currentSection: 0
    property alias keyword: searchBox.text
    readonly property string voltageFilter: ""
    readonly property int contactFilter: 0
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
        implicitHeight: page.touchMode ? metrics.controlHeight : 42
        Layout.minimumHeight: implicitHeight
        font.pixelSize: metrics.bodySize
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
        anchors.margins: metrics.gap + 6
        columns: page.splitView ? 2 : 1
        columnSpacing: metrics.gap
        readonly property int listWidth: Math.round(Math.max(300, (width - columnSpacing) * 0.32))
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
            color: metrics.surface
            radius: 5
            ColumnLayout {
            anchors.fill: parent
            anchors.margins: 1
            anchors.topMargin: metrics.gap + 4
            spacing: metrics.gap + 4
            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: metrics.gap + 4
                Layout.rightMargin: metrics.gap + 4
                Label {
                    text: "型号列表"
                    color: metrics.text
                    font.pixelSize: metrics.titleSize + 3
                    font.bold: true
                }
                Label { text: "（" + page.totalCount + " 条）"; color: metrics.secondaryText; font.pixelSize: metrics.captionSize }
                Item { Layout.fillWidth: true }
                Action {
                    primary: true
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
                Layout.leftMargin: metrics.gap + 4
                Layout.rightMargin: metrics.gap + 4
                spacing: metrics.controlSpacing
                IndustrialTextField {
                    id: searchBox
                    touchMode: page.touchMode
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.preferredHeight: page.touchMode ? metrics.controlHeight : 42
                    placeholderText: "搜索型号"
                    clearable: true
                    onCleared: page.submitSearch()
                    onAccepted: page.submitSearch()
                }
                Action {
                    primary: true
                    text: "查询"
                    display: AbstractButton.IconOnly
                    icon.source: page.actionIcon("M10 17a7 7 0 1 0 0-14 7 7 0 0 0 0 14m5-2 5 5")
                    ToolTip.visible: hovered
                    ToolTip.text: text
                    onClicked: page.submitSearch()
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
                    required property int index
                    width: listing.width
                    padding: metrics.gap + 4
                    readonly property bool picked: row.modelData.modelId === page.selectedModelId
                    background: Rectangle {
                        color: row.picked ? (metrics.dark ? "#1d3b57" : "#e0effd") : metrics.surface
                        Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: row.picked ? metrics.accent : metrics.border }
                        Rectangle { visible: row.index === listing.count - 1; anchors.bottom: parent.bottom; width: parent.width; height: 1; color: metrics.border }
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
                                    font.bold: true
                                    font.pixelSize: metrics.bodySize + 2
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
                                text: "删除"
                                enabled: page.operationsAllowed && !page.editorOpen
                                display: AbstractButton.IconOnly
                                Layout.preferredWidth: metrics.controlHeight
                                icon.source: "../icons/action-delete.svg"
                                destructive: true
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
                text: page.totalCount === 0 ? "暂无继电器型号" : ""
                visible: text.length > 0
                color: metrics.secondaryText
            }
            RowLayout {
                Layout.fillWidth: true
                visible: page.pageCount > 1
                Action {
                    text: "上一页"
                    icon.source: "data:image/svg+xml," + encodeURIComponent('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path d="M20 12H5m6-6-6 6 6 6" fill="none" stroke="black" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"/></svg>')
                    enabled: page.currentPage > 1
                    onClicked: page.pageRequested(page.currentPage - 1)
                }
                TextLine {
                    horizontalAlignment: Text.AlignHCenter
                    text: page.currentPage + " / " + page.pageCount + " · 共 " + page.totalCount + " 条"
                }
                Action {
                    text: "下一页"
                    icon.source: "../icons/home-arrow.svg"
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
