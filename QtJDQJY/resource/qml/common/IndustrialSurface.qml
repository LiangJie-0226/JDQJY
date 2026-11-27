// 作者 Liangjie，2026-11-26。用于表单、列表行和状态区的公共底板。
import QtQuick

Rectangle {
    id: surface
    property bool touchMode: false
    property bool highlighted: false
    property bool inset: false
    UiMetrics { id: metrics; touch: surface.touchMode }
    radius: 7
    color: highlighted ? (metrics.dark ? "#163854" : "#e0effd")
           : inset ? metrics.canvas : metrics.card
    border.color: highlighted ? metrics.accent : metrics.border
}
