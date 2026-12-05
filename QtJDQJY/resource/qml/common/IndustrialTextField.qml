// 作者 Liangjie，2026-11-26。统一单行输入框的文字、占位提示和焦点边框。
import QtQuick
import QtQuick.Controls.Basic

TextField {
    id: field
    property bool touchMode: false
    property bool clearable: false
    signal cleared()
    UiMetrics { id: metrics; touch: field.touchMode }

    rightPadding: clearButton.visible ? clearButton.width + padding + 2 : padding
    font.pixelSize: metrics.bodySize
    color: enabled ? metrics.text : metrics.secondaryText
    placeholderTextColor: metrics.secondaryText
    selectionColor: metrics.accent
    selectedTextColor: metrics.colors.highlightedText

    IndustrialButton {
        id: clearButton
        objectName: "clearQueryButton"
        visible: field.clearable && field.enabled && !field.readOnly && field.text.length > 0
        anchors.right: parent.right
        anchors.rightMargin: 2
        anchors.verticalCenter: parent.verticalCenter
        width: field.touchMode ? 44 : 32
        height: Math.min(implicitHeight, field.height - 4)
        touchMode: field.touchMode
        text: qsTr("清空查询")
        display: AbstractButton.IconOnly
        icon.source: dismissIcon
        icon.width: field.touchMode ? 20 : 16
        icon.height: field.touchMode ? 20 : 16
        icon.color: hovered || visualFocus ? metrics.accent : metrics.secondaryText
        padding: 2
        Accessible.name: text
        ToolTip.visible: hovered
        ToolTip.text: text
        background: Rectangle {
            radius: metrics.controlRadius
            color: clearButton.hovered || clearButton.down ? metrics.selection : "transparent"
            border.color: metrics.accent
            border.width: clearButton.visualFocus ? 1 : 0
        }
        onClicked: {
            field.clear()
            field.forceActiveFocus(Qt.OtherFocusReason)
            field.cleared()
        }
    }

    background: IndustrialSurface {
        touchMode: field.touchMode
        implicitHeight: metrics.controlHeight
        inset: true
        highlighted: field.activeFocus
        border.width: field.activeFocus ? 2 : 1
    }
}
