// 作者 Liangjie，2026-11-26。明确确认动作，并保证触摸模式下的按钮高度。
import QtQuick
import QtQuick.Controls.Basic

Dialog {
    id: dialog
    property bool touchMode: false
    property bool destructive: false
    property string confirmText: qsTr("确定")
    property string cancelText: qsTr("取消")
    property url confirmIcon
    UiMetrics { id: metrics; touch: dialog.touchMode }
    palette.windowText: metrics.text
    palette.text: metrics.text

    header: Label {
        visible: dialog.title.length > 0
        text: dialog.title
        color: metrics.text
        font.pixelSize: metrics.titleSize
        font.bold: true
        padding: dialog.padding
        elide: Text.ElideRight
    }

    background: Rectangle {
        radius: 10
        color: metrics.card
        border.color: metrics.border
    }
    footer: DialogButtonBox {
        implicitHeight: Math.max(cancelButton.visible ? cancelButton.implicitHeight : 0,
                                 confirmButton.visible ? confirmButton.implicitHeight : 0)
                        + topPadding + bottomPadding
        background: Item {}
        spacing: metrics.gap
        alignment: Qt.AlignRight
        IndustrialButton {
            id: cancelButton
            touchMode: dialog.touchMode
            text: dialog.cancelText
            icon.source: dismissIcon
            visible: text.length > 0
            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
        }
        IndustrialButton {
            id: confirmButton
            touchMode: dialog.touchMode
            destructive: dialog.destructive
            primary: !destructive
            text: dialog.confirmText
            icon.source: destructive ? "../../icons/action-delete.svg"
                         : dialog.confirmIcon.toString().length > 0 ? dialog.confirmIcon
                         : dialog.cancelText.length === 0 ? dismissIcon : "../../icons/check.svg"
            DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
        }
    }
}
