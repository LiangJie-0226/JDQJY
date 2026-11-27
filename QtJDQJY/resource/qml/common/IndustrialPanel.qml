// 作者 Liangjie，2026-11-26。统一分组面板的标题、边框和内边距。
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Frame {
    id: panel
    property bool touchMode: false
    property string heading: ""
    property string hint: ""
    property string iconName: ""
    property url iconSource: iconName.length ? "../../icons/" + iconName : ""
    default property alias panelContent: body.data
    UiMetrics { id: metrics; touch: panel.touchMode }
    padding: metrics.gap
    background: Rectangle {
        radius: 9
        color: metrics.card
        border.color: metrics.border
    }
    contentItem: ColumnLayout {
        spacing: metrics.gap
        RowLayout {
            Layout.fillWidth: true
            visible: panel.heading.length > 0
            Image { visible: source.toString().length > 0; source: panel.iconSource; Layout.preferredWidth: 22; Layout.preferredHeight: 22 }
            Label { text: panel.heading; color: metrics.text; font.bold: true; font.pixelSize: metrics.titleSize }
            Label { Layout.fillWidth: true; visible: panel.hint.length > 0; text: panel.hint; color: metrics.secondaryText; wrapMode: Text.Wrap; font.pixelSize: metrics.captionSize }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; visible: panel.heading.length > 0; color: metrics.border }
        ColumnLayout { id: body; Layout.fillWidth: true; spacing: metrics.gap }
    }
}
