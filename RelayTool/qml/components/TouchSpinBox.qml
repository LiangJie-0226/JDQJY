import QtQuick
import QtQuick.Controls as Controls
import ".."

Controls.SpinBox {
    id: control
    Theme { id: metrics }
    implicitHeight: metrics.controlHeight
    implicitWidth: Math.max(160, metrics.spinButtonWidth * 2 + 64)
    font.pixelSize: metrics.fontBody
    padding: 4
    leftPadding: metrics.spinButtonWidth + 8
    rightPadding: metrics.spinButtonWidth + 8
    function openKeyboard() { keyboard.edit(control, true, true) }
    TouchKeyboard { id: keyboard }
    contentItem: TextInput {
        objectName: "spinEditor"
        text: control.displayText
        font: control.font
        color: control.enabled ? metrics.textMain : metrics.textWeak
        selectionColor: metrics.primary
        selectedTextColor: "#ffffff"
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        readOnly: !control.editable
        validator: control.validator
        inputMethodHints: control.inputMethodHints
        selectByMouse: true
        clip: true
    }
    background: Rectangle {
        radius: metrics.radius
        color: control.enabled ? metrics.inputBg : metrics.cardAlt
        border.color: control.activeFocus || control.contentItem.activeFocus ? metrics.primary : metrics.border
        border.width: control.activeFocus || control.contentItem.activeFocus ? 2 : 1
        Behavior on border.color { ColorAnimation { duration: metrics.motionFast } }
    }
    up.indicator: Rectangle {
        objectName: "spinIncrease"
        x: control.width - width - 1
        y: 1
        width: metrics.spinButtonWidth
        height: control.height - 2
        implicitWidth: metrics.spinButtonWidth
        implicitHeight: metrics.controlHeight
        radius: metrics.radius - 1
        color: control.up.pressed ? metrics.primary : control.up.hovered ? metrics.borderLight : metrics.cardAlt
        Rectangle { anchors.left: parent.left; width: parent.radius; height: parent.height; color: parent.color }
        Rectangle { anchors.left: parent.left; width: 1; height: parent.height; color: metrics.border }
        Text { anchors.centerIn: parent; text: "+"; font.pixelSize: metrics.touch ? 24 : 20; color: !control.enabled || control.value >= control.to ? metrics.textWeak : control.up.pressed ? "#ffffff" : metrics.textMain }
        Behavior on color { ColorAnimation { duration: metrics.motionFast } }
    }
    down.indicator: Rectangle {
        objectName: "spinDecrease"
        x: 1
        y: 1
        width: metrics.spinButtonWidth
        height: control.height - 2
        implicitWidth: metrics.spinButtonWidth
        implicitHeight: metrics.controlHeight
        radius: metrics.radius - 1
        color: control.down.pressed ? metrics.primary : control.down.hovered ? metrics.borderLight : metrics.cardAlt
        Rectangle { anchors.right: parent.right; width: parent.radius; height: parent.height; color: parent.color }
        Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: metrics.border }
        Text { anchors.centerIn: parent; text: "−"; font.pixelSize: metrics.touch ? 24 : 20; color: !control.enabled || control.value <= control.from ? metrics.textWeak : control.down.pressed ? "#ffffff" : metrics.textMain }
        Behavior on color { ColorAnimation { duration: metrics.motionFast } }
    }
    TapHandler {
        acceptedDevices: PointerDevice.TouchScreen | PointerDevice.Stylus
        onTapped: function(eventPoint) {
            if (control.editable && eventPoint.position.x > metrics.spinButtonWidth && eventPoint.position.x < control.width - metrics.spinButtonWidth)
                control.openKeyboard()
        }
    }
}
