// 作者 Liangjie，2026-11-26。统一主操作、选中、禁用和键盘焦点样式。
import QtQuick
import QtQuick.Controls.Basic

Button {
    id: button
    property bool touchMode: false
    property bool primary: false
    property bool destructive: false
    property bool selected: false
    readonly property url folderIcon: "data:image/svg+xml," + encodeURIComponent(
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path d="M3 19V5h6l2 3h10l-2 11H3l3-8h15" fill="none" stroke="black" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"/></svg>')
    readonly property url dismissIcon: "data:image/svg+xml," + encodeURIComponent(
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path d="M6 6l12 12M18 6L6 18" fill="none" stroke="black" stroke-width="2" stroke-linecap="round"/></svg>')
    UiMetrics { id: metrics; touch: button.touchMode }
    implicitHeight: Math.max(metrics.controlHeight, implicitContentHeight + 16)
    leftPadding: metrics.controlPadding
    rightPadding: metrics.controlPadding
    spacing: metrics.controlSpacing
    font.pixelSize: metrics.bodySize
    font.bold: primary || destructive || selected
    palette.buttonText: !enabled ? (metrics.dark ? "#7e92ac" : "#657689")
                        : destructive ? "#ffffff" : primary ? (metrics.dark ? "#061826" : "#ffffff")
                        : selected ? metrics.accent : metrics.text
    icon.color: palette.buttonText
    icon.width: metrics.controlIconSize
    icon.height: metrics.controlIconSize
    background: Rectangle {
        radius: metrics.controlRadius
        color: !button.enabled ? (metrics.dark ? "#102036" : "#e8edf3")
               : button.destructive ? (button.down ? "#8d253c" : "#a52c47")
               : button.primary ? (metrics.dark ? (button.down ? "#29a5ce" : "#52d7f1")
                                                 : (button.down ? "#1155a0" : "#1467bf"))
               : button.selected ? (metrics.dark ? "#163854" : "#e0effd")
               : button.hovered || button.down ? metrics.card : metrics.surface
        border.color: button.visualFocus || button.selected ? metrics.accent : metrics.border
        border.width: button.visualFocus ? 2 : 1
    }
}
