import QtQuick
import QtQuick.Controls as Controls
import ".."

Controls.TextField {
    id: control
    Theme { id: metrics }
    implicitHeight: Math.max(metrics.controlHeight, implicitBackgroundHeight + topInset + bottomInset, contentHeight + topPadding + bottomPadding)
    implicitWidth: Math.max(metrics.controlWidth, implicitBackgroundWidth + leftInset + rightInset, contentWidth + leftPadding + rightPadding)
    font.pixelSize: metrics.fontBody
    color: metrics.textMain
    placeholderTextColor: metrics.textWeak
    background: Rectangle {
        implicitWidth: metrics.controlWidth; implicitHeight: metrics.controlHeight
        radius: metrics.radius; color: metrics.inputBg
        border.color: control.text.length && !control.acceptableInput ? metrics.error : control.activeFocus ? metrics.primary : metrics.border
        border.width: control.activeFocus ? 2 : 1
        Behavior on border.color { ColorAnimation { duration: metrics.motionFast } }
    }
    selectByMouse: true
    property bool numericInput: false
    function openKeyboard() { keyboard.edit(control, numericInput, false) }
    TapHandler {
        acceptedDevices: PointerDevice.TouchScreen | PointerDevice.Stylus
        onTapped: if (!control.readOnly) control.openKeyboard()
    }
    TouchKeyboard { id: keyboard }
}
