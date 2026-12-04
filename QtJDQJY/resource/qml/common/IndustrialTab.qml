// 作者 Liangjie，2026-11-26。统一业务页签选中样式和图标配色。
import QtQuick
import QtQuick.Controls.Basic

TabButton {
    id: tab
    property bool touchMode: false
    UiMetrics { id: metrics; touch: tab.touchMode }
    implicitHeight: metrics.navigationHeight
    leftPadding: metrics.controlPadding
    rightPadding: metrics.controlPadding
    spacing: metrics.controlSpacing
    font.pixelSize: metrics.bodySize
    font.bold: checked
    // Basic TabButton 分别从 windowText 和 brightText 读取选中与未选中文字。
    palette.windowText: tab.enabled ? metrics.text : metrics.secondaryText
    palette.brightText: tab.enabled ? metrics.text : metrics.secondaryText
    icon.color: tab.checked && tab.enabled ? metrics.accent : tab.palette.windowText
    icon.width: metrics.controlIconSize
    icon.height: metrics.controlIconSize
    background: IndustrialSurface {
        touchMode: tab.touchMode
        radius: metrics.controlRadius
        highlighted: tab.checked
        border.color: tab.checked ? metrics.selectionBorder : tab.visualFocus || tab.hovered ? metrics.accent : metrics.border
        border.width: tab.visualFocus ? 2 : 1
    }
}
