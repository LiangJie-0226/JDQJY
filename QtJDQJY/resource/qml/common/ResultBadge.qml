// 作者 Liangjie，2026-11-26。用文字和颜色共同表示结果和启用状态。
import QtQuick
import QtQuick.Controls.Basic

Rectangle {
    id: badge
    property bool touchMode: false
    property string text: ""
    property string tone: "neutral"
    UiMetrics { id: metrics; touch: badge.touchMode }
    readonly property color accent: tone === "pass" ? metrics.success
                                  : tone === "fail" ? metrics.error
                                  : tone === "active" ? metrics.accent : metrics.secondaryText
    implicitWidth: caption.implicitWidth + 16
    implicitHeight: caption.implicitHeight + 8
    radius: height / 2
    color: metrics.surface
    border.color: accent
    Label {
        id: caption
        anchors.centerIn: parent
        text: badge.text
        color: badge.accent
        font.pixelSize: metrics.captionSize
        font.bold: true
    }
}
