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
    property int connectedStations: -1
    // 现有工作流仍向状态对象写入这些字段，供后续页面对齐时迁移。
    property string sessionText: ""
    property string modelText: ""
    property string lotText: ""
    property string voltageText: ""
    property string roundText: ""
    readonly property bool narrow: width < (touchMode ? 740 : 600)
    implicitHeight: metrics.captionSize + (touchMode ? 18 : 14)
    UiMetrics { id: metrics; touch: bar.touchMode }
    color: metrics.card
    radius: 0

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
            text: bar.message
            horizontalAlignment: Text.AlignLeft
            ToolTip.visible: feedbackHover.hovered && truncated
            ToolTip.text: text
            HoverHandler { id: feedbackHover }
        }
        StatusLabel {
            Layout.fillWidth: false
            text: bar.clockText.replace(/^时间\s*/, "") || "—"
        }
        StatusLabel {
            Layout.fillWidth: false
            text: (bar.narrow ? qsTr("在线 %1") : qsTr("工位在线 %1")).arg(bar.connectedStations < 0 ? "—" : bar.connectedStations + "/8")
            color: bar.connectedStations > 0 ? metrics.success : metrics.secondaryText
        }
    }
}
