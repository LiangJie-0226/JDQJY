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
    palette.windowText: metrics.accent
    palette.brightText: metrics.text
    icon.color: checked ? palette.windowText : palette.brightText
    icon.width: metrics.controlIconSize
    icon.height: metrics.controlIconSize
    background: IndustrialSurface {
        touchMode: tab.touchMode
        radius: metrics.controlRadius
        highlighted: tab.checked || tab.visualFocus
    }
}
