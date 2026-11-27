// 作者 Liangjie，2026-11-26。统一下拉框、选项列表和键盘焦点的配色。
import QtQuick
import QtQuick.Controls.Basic

ComboBox {
    id: picker
    property bool touchMode: false
    UiMetrics { id: metrics; touch: picker.touchMode }

    font.pixelSize: metrics.bodySize
    palette.buttonText: enabled ? metrics.text : metrics.secondaryText
    palette.text: metrics.text
    palette.window: metrics.surface
    palette.base: metrics.canvas
    palette.dark: metrics.secondaryText
    palette.mid: metrics.border
    palette.highlight: metrics.accent
    palette.highlightedText: metrics.colors.highlightedText

    delegate: ItemDelegate {
        id: option
        required property int index
        width: ListView.view.width
        implicitHeight: metrics.controlHeight
        text: picker.textAt(index)
        highlighted: picker.highlightedIndex === index
        hoverEnabled: picker.hoverEnabled
        contentItem: Label {
            text: option.text
            color: metrics.text
            font.pixelSize: metrics.bodySize
            font.bold: picker.currentIndex === option.index
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
        }
        background: IndustrialSurface {
            touchMode: picker.touchMode
            inset: true
            highlighted: option.highlighted || picker.currentIndex === option.index
            border.width: highlighted ? 1 : 0
        }
    }

    background: IndustrialSurface {
        touchMode: picker.touchMode
        implicitWidth: 124
        implicitHeight: metrics.controlHeight
        inset: true
        highlighted: picker.visualFocus
    }
}
