// 作者 Liangjie，2026-11-26。型号编辑页在切换配置分区时保留编辑状态。
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "common"

IndustrialSurface {
    id: editor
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
        id: tab
        touchMode: editor.touchMode
        width: Math.min(104, Math.max(0, (tabs.availableWidth - 2 * tabs.spacing) / 3))
        readonly property color titleColor: tab.checked ? (metrics.dark ? "#061826" : "#ffffff") : metrics.text
        palette.buttonText: tab.titleColor
        palette.windowText: tab.titleColor
        background: Rectangle {
            topLeftRadius: metrics.controlRadius
            topRightRadius: metrics.controlRadius
            color: tab.checked ? (metrics.dark ? "#89d9e9" : "#1467bf") : metrics.card
            border.color: tab.checked || tab.visualFocus ? metrics.accent : metrics.border
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: metrics.gap
        anchors.bottomMargin: metrics.gap + keyboard.inset
        spacing: 6
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: metrics.controlHeight + metrics.gap
            visible: !editor.compactEditor && editor.heading.length > 0
            color: metrics.card
            Label {
                anchors.fill: parent
                anchors.leftMargin: metrics.gap
                anchors.rightMargin: metrics.gap
                verticalAlignment: Text.AlignVCenter
                text: editor.heading
                color: metrics.text
                font.pixelSize: metrics.titleSize
                font.bold: true
                elide: Text.ElideRight
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: metrics.border }
        }
        TabBar {
            id: tabs
            visible: !editor.compactEditor
            Layout.fillWidth: true
            Layout.preferredHeight: metrics.navigationHeight
            spacing: 3
            background: Item {
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: metrics.border }
            }
            onCurrentIndexChanged: editor.sectionChanged(currentIndex)
            ModelTab { text: "基本信息" }
            ModelTab { text: "测试项目" }
            ModelTab { text: "关联案例" }
        }
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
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
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: controls.implicitHeight + 2 * metrics.gap
            color: metrics.card
            Rectangle { width: parent.width; height: 1; color: metrics.border }
            RowLayout {
            id: controls
            anchors.right: parent.right
            anchors.rightMargin: metrics.gap
            anchors.verticalCenter: parent.verticalCenter
            IndustrialButton {
                visible: editor.readOnly
                touchMode: editor.touchMode
                primary: true
                text: "编辑型号"
                icon.source: "../icons/action-edit.svg"
                onClicked: editor.editRequested()
            }
            IndustrialButton {
                visible: !editor.readOnly
                touchMode: editor.touchMode
                text: "取消"
                Layout.minimumHeight: metrics.controlHeight
                onClicked: editor.cancelRequested()
            }
            IndustrialButton {
                visible: !editor.readOnly
                touchMode: editor.touchMode
                primary: true
                text: "保存"
                icon.source: "../icons/check.svg"
                Layout.minimumHeight: metrics.controlHeight
                onClicked: {
                    Qt.inputMethod.hide()
                    editor.saveRequested()
                }
            }
            }
        }
    }
}
