// 作者 Liangjie，2026-11-26。统一复选框在勾选、禁用和键盘聚焦时的样式。
import QtQuick
import QtQuick.Controls.Basic

CheckBox {
    id: control
    property bool touchMode: false
    UiMetrics { id: metrics; touch: control.touchMode }

    font.pixelSize: metrics.bodySize
    spacing: metrics.gap
    implicitHeight: Math.max(metrics.controlHeight, implicitIndicatorHeight + topPadding + bottomPadding)
    palette.windowText: enabled ? metrics.text : metrics.secondaryText
    indicator: Rectangle {
        implicitWidth: control.touchMode ? 24 : 18
        implicitHeight: implicitWidth
        x: control.mirrored ? control.width - width - control.rightPadding : control.leftPadding
        y: (control.height - height) / 2
        radius: 4
        opacity: control.enabled ? 1 : 0.55
        color: control.checked ? (metrics.dark ? metrics.accent : "#a8d5ff") : metrics.canvas
        border.width: control.visualFocus ? 2 : 1
        border.color: control.checked || control.visualFocus || control.hovered ? metrics.accent : metrics.border

        Image {
            anchors.centerIn: parent
            width: control.touchMode ? 18 : 14
            height: width
            source: "../../icons/check.svg"
            visible: control.checked
        }
        Rectangle {
            anchors.centerIn: parent
            width: parent.width / 2
            height: 2
            color: metrics.text
            visible: control.checkState === Qt.PartiallyChecked
        }
    }
}
