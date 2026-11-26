import QtQuick
import QtQuick.Controls as Controls
import ".."

Controls.ComboBox {
    id: control
    Theme { id: metrics }
    implicitHeight: Math.max(metrics.controlHeight, implicitBackgroundHeight + topInset + bottomInset, implicitContentHeight + topPadding + bottomPadding)
    implicitWidth: Math.max(metrics.touch ? 160 : 132, implicitBackgroundWidth + leftInset + rightInset, implicitContentWidth + leftPadding + rightPadding)
    font.pixelSize: metrics.fontBody
    background: Rectangle {
        implicitWidth: metrics.controlWidth; implicitHeight: metrics.controlHeight
        radius: metrics.radius
        color: control.down ? metrics.border : metrics.cardAlt
        border.color: control.activeFocus ? metrics.primary : metrics.border
        border.width: control.activeFocus ? 2 : 1
        opacity: control.enabled ? 1 : 0.45
    }
    delegate: Controls.ItemDelegate {
        width: ListView.view.width
        implicitHeight: metrics.controlHeight
        text: control.textRole ? (Array.isArray(control.model) ? modelData[control.textRole] : model[control.textRole]) : modelData
        font.pixelSize: metrics.fontBody
        highlighted: control.highlightedIndex === index
    }
}
