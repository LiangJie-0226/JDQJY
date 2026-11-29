// 作者 Liangjie，2026-11-26。首页与工位卡片共用状态颜色和文字。
import QtQuick
import QtQuick.Controls.Basic

Rectangle {
    id: badge
    property bool touchMode: false
    property string stateKey: "offline"
    property bool indicatorOnly: false
    property string captionOverride: ""
    UiMetrics { id: metrics; touch: badge.touchMode }
    // “已停止”是人工中止，与“不合格”区分；琥珀色与状态栏“模拟电源”提示一致。
    readonly property color stateColor: captionOverride === "合格" ? metrics.success
                                       : captionOverride === "不合格" ? metrics.error
                                       : captionOverride === "已停止" ? (metrics.dark ? "#f0b84b" : "#875000")
                                       : stateKey === "running" ? metrics.accent
                                       : (stateKey === "ready" || stateKey === "online") ? metrics.success : metrics.secondaryText
    implicitWidth: statusText.implicitWidth + (indicatorOnly ? 0 : 14)
    implicitHeight: caption.implicitHeight + 6
    radius: height / 2
    color: indicatorOnly ? "transparent" : metrics.surface
    Row {
        id: statusText
        anchors.centerIn: parent
        spacing: 4
        Rectangle {
            visible: badge.indicatorOnly
            anchors.verticalCenter: parent.verticalCenter
            width: 7
            height: 7
            radius: width / 2
            color: badge.stateColor
        }
        Label {
            id: caption
            text: badge.captionOverride || (badge.stateKey === "running" ? "执行中" : badge.stateKey === "ready" ? "就绪"
              : badge.stateKey === "online" ? "在线" : badge.stateKey === "pending" ? "准备中" : "离线")
            color: badge.indicatorOnly ? metrics.text : badge.stateColor
            font.pixelSize: metrics.captionSize
        }
    }
}
