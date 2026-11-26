import QtQuick
import QtQuick.Controls as Controls
import ".."

Controls.Button {
    id: control
    Theme { id: metrics }
    implicitHeight: Math.max(metrics.controlHeight, implicitBackgroundHeight + topInset + bottomInset, implicitContentHeight + topPadding + bottomPadding)
    implicitWidth: Math.max(metrics.controlWidth, implicitBackgroundWidth + leftInset + rightInset, implicitContentWidth + leftPadding + rightPadding)
    font.pixelSize: metrics.fontBody
    palette.buttonText: highlighted || checked ? "#ffffff" : metrics.textMain
    background: Rectangle {
        implicitWidth: metrics.controlWidth; implicitHeight: metrics.controlHeight
        radius: metrics.radius
        color: control.highlighted || control.checked ? metrics.primary : control.down ? metrics.border : control.hovered ? metrics.cardBg : metrics.cardAlt
        border.color: control.activeFocus ? metrics.primary : metrics.border
        border.width: control.activeFocus ? 2 : 1
        opacity: control.enabled ? 1 : 0.45
        Behavior on color { ColorAnimation { duration: metrics.motionFast } }
    }
    scale: down ? 0.96 : 1
    Behavior on scale { NumberAnimation { duration: metrics.motionFast; easing.type: Easing.OutCubic } }
}
