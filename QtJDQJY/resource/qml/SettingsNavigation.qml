// 作者 Liangjie，2026-11-26。顶部标签为小屏设置表单保留可用宽度。
import QtQuick
import QtQuick.Controls.Basic
import "common"

TabBar {
    id: tabs
    property bool touchMode: false
    signal sectionRequested(int section)
    UiMetrics { id: metrics; touch: tabs.touchMode }
    readonly property real preferredTabWidth: Math.min(164, Math.max(110, width * 0.13))
    readonly property real tabWidth: Math.max(0, Math.min(preferredTabWidth,
                                                          (availableWidth - 2 * spacing) / 3))

    onCurrentIndexChanged: sectionRequested(currentIndex)
    spacing: width <= 420 ? 4 : 8
    background: Rectangle { color: metrics.card }

    component SettingsTab: IndustrialTab {
        touchMode: tabs.touchMode
        width: tabs.tabWidth
        display: width >= 104 ? AbstractButton.TextBesideIcon : AbstractButton.TextOnly
        leftPadding: width < 120 ? 4 : 12
        rightPadding: leftPadding
    }
    SettingsTab { text: "运行配置"; icon.source: "../icons/home-gear.svg"; onClicked: tabs.setCurrentIndex(0) }
    SettingsTab { text: "用户管理"; icon.source: "../icons/nav-users.svg"; onClicked: tabs.setCurrentIndex(1) }
    SettingsTab { text: "系统信息"; icon.source: "../icons/nav-about.svg"; onClicked: tabs.setCurrentIndex(2) }
}
