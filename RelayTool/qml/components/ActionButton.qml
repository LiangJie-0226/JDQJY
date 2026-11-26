import QtQuick
import QtQuick.Controls
import ".."

TouchButton {
    id: control
    Theme { id: metrics }
    property string symbol: ""
    property string description: text
    display: AbstractButton.TextBesideIcon
    implicitHeight: metrics.touch ? 48 : 32
    implicitWidth: Math.max(64, implicitContentWidth + leftPadding + rightPadding)
    leftPadding: 10
    rightPadding: 10
    topPadding: 4
    bottomPadding: 4
    spacing: 6
    font.pixelSize: metrics.touch ? 15 : 13
    icon.source: symbol.length ? "qrc:/qml/icons/" + symbol + ".svg" : ""
    icon.width: metrics.touch ? 22 : 18
    icon.height: metrics.touch ? 22 : 18
    icon.color: control.enabled ? metrics.primary : metrics.textWeak
    Accessible.name: description
    ToolTip.visible: hovered || down
    ToolTip.delay: 600
    ToolTip.text: description
}
