// 作者 Liangjie，2026-11-26。启动失败时允许在小屏滚动查看完整原因。
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "common"

Rectangle {
    id: page
    property string heading: qsTr("数据库初始化失败")
    property string message: ""
    signal closeRequested()
    UiMetrics { id: metrics; touch: true }
    color: metrics.surface
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: metrics.gap
        Label {
            text: page.heading
            color: metrics.text
            font.pixelSize: metrics.titleSize
        }
        ScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            Label {
                width: scroll.availableWidth
                text: page.message
                color: metrics.secondaryText
                wrapMode: Text.WrapAnywhere
            }
        }
        IndustrialButton {
            touchMode: true
            Layout.alignment: Qt.AlignRight
            Layout.minimumHeight: metrics.controlHeight
            text: "关闭"
            icon.source: dismissIcon
            onClicked: page.closeRequested()
        }
    }
}
