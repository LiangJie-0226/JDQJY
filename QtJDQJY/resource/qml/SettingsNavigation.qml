// 作者 Liangjie，2026-11-26。顶部标签为小屏设置表单保留可用宽度。
import QtQuick
import QtQuick.Controls.Basic
import "common"

TabBar {
    id: tabs
    property bool touchMode: false
    signal sectionRequested(int section)
    UiMetrics { id: metrics; touch: tabs.touchMode }
    readonly property color tabAccent: metrics.dark ? "#91e9f3" : metrics.accent
    readonly property real preferredTabWidth: width <= 420 ? availableWidth / 3
        : Math.min(210, Math.max(110, (width + 2 * metrics.gap) * 0.17))
    readonly property real tabWidth: Math.max(0, Math.min(preferredTabWidth,
                                                          (availableWidth - 2 * spacing) / 3))

    onCurrentIndexChanged: sectionRequested(currentIndex)
    spacing: width <= 420 ? 4 : 8
    leftPadding: width <= 420 ? 0 : 6
    rightPadding: leftPadding
    background: Rectangle {
        color: metrics.surface
        Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; height: 1; color: tabs.tabAccent }
    }
    component SettingsTab: IndustrialTab {
        id: tab
        touchMode: tabs.touchMode
        width: tabs.tabWidth
        display: width >= 104 ? AbstractButton.TextBesideIcon : AbstractButton.TextOnly
        leftPadding: width < 120 ? 4 : 12
        rightPadding: leftPadding
        spacing: width < 120 ? 4 : 7
        font.pixelSize: tabs.width <= 420 ? 13 : 15
        font.weight: Font.DemiBold
        readonly property color titleColor: tab.checked && metrics.dark ? "#eff9ff" : metrics.text
        palette.buttonText: tab.titleColor
        palette.windowText: tab.titleColor
        icon.color: tab.checked ? tabs.tabAccent : metrics.text
        icon.width: 19
        icon.height: 19
        background: Rectangle {
            color: tab.checked && !metrics.dark ? "#e0effd" : metrics.card
            topLeftRadius: 8
            topRightRadius: 8
            border.color: tab.checked || tab.visualFocus || tab.hovered ? tabs.tabAccent : metrics.border
            gradient: metrics.dark ? (tab.checked ? selectedGradient : idleGradient) : null
            Gradient {
                id: selectedGradient
                GradientStop { position: 0; color: "#477590" }
                GradientStop { position: 1; color: "#243e67" }
            }
            Gradient {
                id: idleGradient
                GradientStop { position: 0; color: metrics.card }
                GradientStop { position: 1; color: metrics.surface }
            }
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: tabs.tabAccent
            }
            Rectangle {
                visible: tab.checked && metrics.dark
                x: 6
                width: Math.max(0, parent.width - 12)
                height: 2
                radius: 1
                color: tabs.tabAccent
            }
        }
    }
    SettingsTab { text: "运行配置"; icon.source: "../icons/home-gear.svg"; onClicked: tabs.setCurrentIndex(0) }
    SettingsTab { text: "用户管理"; icon.source: "../icons/nav-users.svg"; onClicked: tabs.setCurrentIndex(1) }
    SettingsTab { text: "系统信息"; icon.source: "../icons/nav-about.svg"; onClicked: tabs.setCurrentIndex(2) }
}
