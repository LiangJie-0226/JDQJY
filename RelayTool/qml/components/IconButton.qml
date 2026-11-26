import QtQuick
import QtQuick.Controls
import ".."

TouchButton {
    id: button
    Theme { id: metrics }
    property string symbol: ""
    property string badge: ""
    implicitWidth: metrics.controlWidth
    implicitHeight: metrics.controlHeight
    display: AbstractButton.IconOnly
    icon.source: symbol.length ? "qrc:/qml/icons/" + symbol + ".svg" : ""
    icon.width: metrics.iconSize
    icon.height: metrics.iconSize
    icon.color: (highlighted || checked) ? palette.highlightedText : palette.buttonText
    background: Rectangle {
        implicitWidth: metrics.controlWidth
        implicitHeight: metrics.controlHeight
        radius: 6
        color: (button.highlighted || button.checked) ? button.palette.highlight : button.down ? button.palette.mid : button.palette.button
        border.color: button.activeFocus ? button.palette.highlight : button.palette.mid
        border.width: button.activeFocus ? 2 : 1
        Behavior on color { ColorAnimation { duration: metrics.motionFast } }
        Behavior on border.color { ColorAnimation { duration: metrics.motionFast } }
        opacity: button.enabled ? 1 : 0.5
    }
    Rectangle {
        visible: button.badge.length > 0
        anchors.top: parent.top
        anchors.right: parent.right
        width: badgeText.implicitWidth + 6
        height: badgeText.implicitHeight + 2
        radius: 3
        color: button.palette.highlight
        Text { id: badgeText; anchors.centerIn: parent; text: button.badge; color: button.palette.highlightedText; font.pixelSize: metrics.touch ? 12 : 10 }
    }
    Accessible.name: text
    ToolTip.visible: hovered || down
    ToolTip.delay: 600
    ToolTip.text: text
}
