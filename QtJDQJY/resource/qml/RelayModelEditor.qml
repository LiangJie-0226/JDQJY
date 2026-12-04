// 作者 Liangjie，2026-11-26。型号编辑页在切换配置分区时保留编辑状态。
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "common"

IndustrialSurface {
    id: editor
    color: metrics.surface
    radius: 5
    clip: true
    property string feedback: ""
    property string heading: ""
    property bool readOnly: false
    property alias currentSection: tabs.currentIndex
    readonly property bool compactEditor: keyboard.inset > 0 && height - keyboard.inset < 210
    onHeightChanged: Qt.callLater(revealFocusedField)
    onWidthChanged: Qt.callLater(revealFocusedField)
    signal sectionChanged(int index)
    signal saveRequested()
    signal cancelRequested()
    signal editRequested()
    UiMetrics { id: metrics; touch: editor.touchMode }
    KeyboardAvoidance {
        id: keyboard
        objectName: "relayModelKeyboardAvoidance"
        target: editor
        enabled: editor.Window.active
        minimumVisibleHeight: 2 * metrics.controlHeight + 2 * metrics.gap + 6
        onInsetChanged: Qt.callLater(editor.revealFocusedField)
    }
    Shortcut {
        sequences: [StandardKey.Cancel]
        enabled: editor.visible && !editor.readOnly
        onActivated: editor.cancelRequested()
    }

    function revealFocusedField() {
        const field = editor.Window.window?.activeFocusItem
        if (!field || !editor.visible)
            return
        let ancestor = field.parent
        while (ancestor && ancestor !== editor) {
            const viewport = ancestor as Flickable
            if (viewport) {
                keyboard.reveal(field, viewport, field instanceof TextArea ? field.cursorRectangle : undefined)
                return
            }
            ancestor = ancestor.parent
        }
    }

    Connections {
        target: editor.Window.window
        function onActiveFocusItemChanged() { Qt.callLater(editor.revealFocusedField) }
    }

    component ModelTab: IndustrialTab {
        touchMode: editor.touchMode
        width: Math.min(editor.touchMode ? 144 : 115, Math.max(0, (tabs.availableWidth - 2 * tabs.spacing) / 3))
        display: width >= 108 ? AbstractButton.TextBesideIcon : AbstractButton.TextOnly
        leftPadding: width < 108 ? 4 : metrics.controlPadding
        rightPadding: leftPadding
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 1
        anchors.bottomMargin: metrics.gap + keyboard.inset
        spacing: metrics.gap
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: (editor.touchMode ? metrics.controlHeight : 42) + 2 * (metrics.gap + 3)
            visible: !editor.compactEditor
            color: metrics.card
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: metrics.gap + 4
                anchors.rightMargin: metrics.gap + 4
                spacing: metrics.gap
                Label {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: editor.heading
                    color: metrics.text
                    font.pixelSize: metrics.titleSize
                    font.bold: true
                    elide: Text.ElideRight
                }
                IndustrialButton {
                    visible: editor.readOnly
                    touchMode: editor.touchMode
                    primary: true
                    Layout.minimumHeight: editor.touchMode ? metrics.controlHeight : 42
                    text: "编辑型号"
                    icon.source: "../icons/action-edit.svg"
                    onClicked: editor.editRequested()
                }

            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: metrics.border }
        }
        TabBar {
            id: tabs
            visible: !editor.compactEditor
            Layout.fillWidth: true
            Layout.leftMargin: metrics.gap + 4
            Layout.rightMargin: metrics.gap + 4
            Layout.preferredHeight: metrics.navigationHeight + 2
            spacing: 3
            background: Item {
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: metrics.border }
            }
            onCurrentIndexChanged: editor.sectionChanged(currentIndex)
            ModelTab { text: "基本信息"; icon.source: "../icons/nav-about.svg"; onClicked: tabs.setCurrentIndex(0) }
            ModelTab { text: "测试项目"; icon.source: "../icons/tab-task.svg"; onClicked: tabs.setCurrentIndex(1) }
            ModelTab { text: "关联案例"; icon.source: "../icons/tab-testcase.svg"; onClicked: tabs.setCurrentIndex(2) }
        }
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: metrics.gap + 4
            Layout.rightMargin: metrics.gap + 4
            currentIndex: tabs.currentIndex
            RelayModelBasics {
                objectName: "modelBasics"
                touchMode: editor.touchMode
                readOnly: editor.readOnly
                onNotesCursorMoved: Qt.callLater(editor.revealFocusedField)
            }
            RelayModelMetrics {
                objectName: "modelMetrics"
                touchMode: editor.touchMode
                compactEditor: editor.compactEditor
                readOnly: editor.readOnly
            }
            RelayModelCases { objectName: "modelCases"; touchMode: editor.touchMode; readOnly: editor.readOnly }
        }
        Label {
            Layout.fillWidth: true
            visible: text.length > 0 && !editor.compactEditor
            wrapMode: Text.WrapAnywhere
            text: editor.feedback
            color: metrics.error
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: metrics.gap + 4
            Layout.rightMargin: metrics.gap + 4
            visible: !editor.readOnly && !editor.compactEditor
            spacing: metrics.controlSpacing
            Item { Layout.fillWidth: true }
            IndustrialButton {
                touchMode: editor.touchMode
                text: "取消"
                icon.source: dismissIcon
                Layout.minimumHeight: editor.touchMode ? metrics.controlHeight : 42
                onClicked: editor.cancelRequested()
            }
            IndustrialButton {
                touchMode: editor.touchMode
                primary: true
                text: "保存"
                icon.source: "../icons/check.svg"
                Layout.minimumHeight: editor.touchMode ? metrics.controlHeight : 42
                onClicked: {
                    Qt.inputMethod.hide()
                    editor.saveRequested()
                }
            }
        }
    }
}
