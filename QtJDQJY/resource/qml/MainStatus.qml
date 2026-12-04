// 作者 Liangjie，2026-11-26。时钟和在线数在主页面切换时持续显示。
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "common"

IndustrialSurface {
    id: bar
    property string clockText: ""
    property string message: ""
    property string pageMessage: ""
    property bool simulatedPower: false
    property int connectedStations: -1
    property real bottomCornerRadius: 0
    readonly property bool narrow: width < (touchMode ? 740 : 600)
    implicitHeight: metrics.captionSize + (touchMode ? 18 : 14)
    UiMetrics { id: metrics; touch: bar.touchMode }
    color: metrics.card
    radius: 0
    bottomLeftRadius: bottomCornerRadius
    bottomRightRadius: bottomCornerRadius
    border.width: 0

    Rectangle {
        objectName: "statusTopSeparator"
        anchors.top: parent.top
        width: parent.width
        height: 1
        color: metrics.border
    }

    component StatusLabel: Label {
        color: metrics.secondaryText
        font.pixelSize: metrics.captionSize
        elide: Text.ElideRight
        Layout.minimumWidth: 0
        Layout.fillWidth: true
    }

    RowLayout {
        id: content
        anchors.fill: parent
        anchors.leftMargin: metrics.gap
        anchors.rightMargin: metrics.gap
        spacing: metrics.gap
        StatusLabel {
            objectName: "simulatedPowerBadge"
            Layout.fillWidth: false
            visible: bar.simulatedPower
            text: qsTr("模拟电源 · 非实物")
            color: metrics.dark ? "#f0b84b" : "#875000"
            font.bold: true
        }
        StatusLabel {
            text: bar.pageMessage || bar.message
            horizontalAlignment: Text.AlignLeft
            ToolTip.visible: feedbackHover.hovered && truncated
            ToolTip.text: text
            HoverHandler { id: feedbackHover }
        }
        StatusLabel {
            Layout.fillWidth: false
            Layout.minimumWidth: implicitWidth
            text: bar.clockText.replace(/^时间\s*/, "") || "—"
        }
        StatusLabel {
            Layout.fillWidth: false
            Layout.minimumWidth: implicitWidth
            text: (bar.narrow ? qsTr("在线 %1") : qsTr("工位在线 %1")).arg(bar.connectedStations < 0 ? "—" : bar.connectedStations + "/8")
            color: bar.connectedStations > 0 ? metrics.success : metrics.secondaryText
        }
    }
}
