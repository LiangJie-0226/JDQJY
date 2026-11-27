// 作者 Liangjie，2026-11-26。统一多行输入及只读文本的对比度。
import QtQuick
import QtQuick.Controls.Basic

TextArea {
    id: area
    property bool touchMode: false
    UiMetrics { id: metrics; touch: area.touchMode }

    font.pixelSize: metrics.bodySize
    color: enabled ? metrics.text : metrics.secondaryText
    placeholderTextColor: metrics.secondaryText
    selectionColor: metrics.accent
    selectedTextColor: metrics.colors.highlightedText
    wrapMode: TextEdit.Wrap

    background: IndustrialSurface {
        touchMode: area.touchMode
        inset: true
        highlighted: area.activeFocus
        border.width: area.activeFocus ? 2 : 1
    }
}
