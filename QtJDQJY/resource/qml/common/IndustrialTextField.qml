// 作者 Liangjie，2026-11-26。统一单行输入框的文字、占位提示和焦点边框。
import QtQuick
import QtQuick.Controls.Basic

TextField {
    id: field
    property bool touchMode: false
    UiMetrics { id: metrics; touch: field.touchMode }

    font.pixelSize: metrics.bodySize
    color: enabled ? metrics.text : metrics.secondaryText
    placeholderTextColor: metrics.secondaryText
    selectionColor: metrics.accent
    selectedTextColor: metrics.colors.highlightedText

    background: IndustrialSurface {
        touchMode: field.touchMode
        implicitHeight: metrics.controlHeight
        inset: true
        highlighted: field.activeFocus
        border.width: field.activeFocus ? 2 : 1
    }
}
