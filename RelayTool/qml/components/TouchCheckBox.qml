import QtQuick
import QtQuick.Controls as Controls
import ".."

Controls.CheckBox {
    id: control
    Theme { id: metrics }
    implicitHeight: Math.max(metrics.controlHeight, implicitBackgroundHeight + topInset + bottomInset, implicitContentHeight + topPadding + bottomPadding)
    implicitWidth: Math.max(metrics.controlWidth, implicitBackgroundWidth + leftInset + rightInset, implicitContentWidth + leftPadding + rightPadding)
    font.pixelSize: metrics.fontBody
}
