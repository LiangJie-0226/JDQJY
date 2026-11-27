// 作者 Liangjie，2026-11-26。五个业务入口在窄窗保留图标。
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "common"

ScrollView {
    id: navigation
    property bool touchMode: false
    property bool expanded: true
    property bool settingsAllowed: false
    property int currentPage: 0
    readonly property var titles: ["实验工作台", "校验报告", "型号管理", "测试案例", "系统设置"]
    readonly property var icons: ["tab-task.svg", "tab-report.svg", "tab-relay.svg",
                                  "tab-testcase.svg", "tab-system.svg"]
    signal pageRequested(int page)
    contentWidth: availableWidth
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical.policy: ScrollBar.AlwaysOff

    ColumnLayout {
        width: navigation.availableWidth
        spacing: 6
        Repeater {
            model: navigation.settingsAllowed ? 5 : 4
            IndustrialButton {
                required property int index
                Layout.fillWidth: true
                touchMode: navigation.touchMode
                text: navigation.titles[index]
                icon.source: "../icons/" + navigation.icons[index]
                display: navigation.expanded ? AbstractButton.TextBesideIcon : AbstractButton.IconOnly
                selected: navigation.currentPage === index
                Accessible.name: text
                ToolTip.visible: !navigation.expanded && hovered
                ToolTip.text: text
                onClicked: navigation.pageRequested(index)
            }
        }
    }
}
