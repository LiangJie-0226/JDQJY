// 作者 Liangjie，2026-11-26。首页按窗口宽度排列五个业务入口。
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "common"

ScrollView {
    id: home
    property bool touchMode: false
    property bool settingsAllowed: false
    property var stationSummary: []
    readonly property bool compact: metrics.compactViewport(availableWidth, availableHeight)
    signal pageRequested(int index)
    UiMetrics { id: metrics; touch: home.touchMode }
    contentWidth: availableWidth
    contentHeight: dashboard.height
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical.policy: ScrollBar.AlwaysOff

    ColumnLayout {
        id: dashboard
        width: Math.max(0, home.availableWidth - 2 * metrics.gap)
        x: Math.max(0, (home.availableWidth - width) / 2)
        height: launcher.wide ? Math.max(implicitHeight, home.availableHeight) : implicitHeight
        spacing: Math.round(Math.max(12, Math.min(home.availableWidth * 0.014, 24)))
        Item { id: topInset; Layout.preferredHeight: metrics.gap }
        IndustrialPanel {
            id: statusPanel
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.maximumHeight: implicitHeight
            touchMode: home.touchMode
            visible: home.stationSummary.length > 0

            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                Label {
                    Layout.fillWidth: true
                    text: "工位状态"
                    color: metrics.text
                    font.bold: true
                    font.pixelSize: metrics.bodySize
                }
                Label {
                    text: "在线 " + home.stationSummary.filter(station => station.stateKey !== "offline").length
                          + "/" + home.stationSummary.length
                    color: metrics.secondaryText
                    font.pixelSize: metrics.bodySize
                }
            }
                Flow {
                    id: stations
                    objectName: "homeStationStrip"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    spacing: 6
                    readonly property int columns: width >= (home.touchMode ? 760 : 608) ? 8
                                                   : width >= (home.touchMode ? 352 : 300) ? 4 : 2
                    Repeater {
                        model: home.stationSummary
                        IndustrialSurface {
                            id: station
                            required property var modelData
                            objectName: "homeStationTile"
                            width: Math.floor((stations.width - (stations.columns - 1) * stations.spacing) / stations.columns)
                            height: home.compact && !home.touchMode ? 46 : 60
                            touchMode: home.touchMode
                            inset: false
                            Column {
                                anchors.centerIn: parent
                                spacing: 1
                                Label {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: String(station.modelData.slotIndex + 1).padStart(2, "0")
                                    color: metrics.text
                                    font.pixelSize: metrics.bodySize
                                    font.bold: true
                                }
                                StationBadge {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    touchMode: home.touchMode
                                    stateKey: station.modelData.stateKey === "offline" ? "offline" : "online"
                                    indicatorOnly: true
                                }
                            }
                        }
                    }
                }
        }
        GridLayout {
            id: launcher
            Layout.fillWidth: true
            Layout.fillHeight: wide
            readonly property int fittingColumns: Math.max(1, Math.floor((dashboard.width + columnSpacing)
                                                         / (metrics.bodySize * 15 + columnSpacing)))
            // 宽屏三列等宽，工作台占左列两行；窄屏主入口横跨一行。
            columns: home.availableWidth > 880 && fittingColumns >= 3 ? 3 : home.availableWidth > 520 ? 2 : 1
            uniformCellWidths: true
            rowSpacing: dashboard.spacing
            columnSpacing: dashboard.spacing
            readonly property bool wide: columns === 3
            readonly property int cardHeight: wide ? Math.max(home.touchMode ? 124 : 104,
                Math.floor((home.availableHeight - topInset.Layout.preferredHeight
                            - (statusPanel.visible ? statusPanel.implicitHeight : 0)
                            - bottomInset.Layout.preferredHeight - (statusPanel.visible ? 3 : 2) * dashboard.spacing - launcher.rowSpacing) / 2)) : (home.touchMode ? 96 : 76)

            Repeater {
                model: [
                    { title: "实验工作台", icon: "home-lab.svg", detail: "配置试验参数，执行继电器\n校验并采集测量数据" },
                    { title: "校验报告", icon: "tab-report.svg", detail: "查看、管理与导出\n校验结果报告" },
                    { title: "型号管理", icon: "home-layers.svg", detail: "查找继电器型号库，\n管理型号参数与校验项目" },
                    { title: "测试案例", icon: "tab-testcase.svg", detail: "管理典型测试案例，\n快速复用试验配置" },
                    { title: "系统设置", icon: "home-gear.svg", detail: "配置系统参数、设备通信\n与运行策略" }
                ]
                delegate: Button {
                    id: tile
                    required property int index
                    required property var modelData
                    text: modelData.title
                    enabled: index !== 4 || home.settingsAllowed
                    readonly property bool primary: index === 0
                    objectName: "homeLauncher" + index
                    Layout.row: primary ? 0 : launcher.wide ? Math.floor((index - 1) / 2)
                                             : 1 + Math.floor((index - 1) / launcher.columns)
                    Layout.column: primary ? 0 : launcher.wide ? 1 + (index - 1) % 2
                                                : (index - 1) % launcher.columns
                    Layout.columnSpan: primary && !launcher.wide ? launcher.columns : 1
                    Layout.rowSpan: primary && launcher.wide ? 2 : 1
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumWidth: 0
                    Layout.minimumHeight: implicitContentHeight + topPadding + bottomPadding
                    Layout.preferredHeight: primary ? (launcher.wide ? 2 * launcher.cardHeight + launcher.rowSpacing
                                                       : home.touchMode ? 176 : 144) : launcher.cardHeight
                    padding: home.compact ? 10 : 16
                    Accessible.name: text
                    Accessible.description: enabled ? modelData.detail : "需要管理员权限"
                    onClicked: home.pageRequested(index)
                    background: Rectangle {
                        radius: 10
                        border.color: tile.enabled && (tile.index === 0 || tile.visualFocus || tile.hovered)
                                      ? metrics.accent : metrics.border
                        border.width: tile.visualFocus ? 2 : 1
                        gradient: Gradient {
                            GradientStop {
                                position: 0
                                color: !metrics.dark ? metrics.card : tile.index === 0 ? "#223e77" : "#1a304d"
                            }
                            GradientStop {
                                position: 1
                                color: !metrics.dark ? (tile.index === 0 ? "#e0effd" : metrics.surface)
                                       : tile.index === 0 ? "#1c3370" : "#101f38"
                            }
                        }
                        Image {
                            visible: !tile.primary && tile.enabled
                            source: "../icons/home-arrow.svg"
                            width: 20
                            height: 20
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            anchors.margins: 12
                            opacity: tile.hovered ? 1 : 0.78
                        }
                    }
                    contentItem: GridLayout {
                        columns: tile.primary ? 1 : 2
                        columnSpacing: metrics.gap
                        rowSpacing: 6
                        width: tile.availableWidth
                        Image {
                            source: "../icons/" + tile.modelData.icon
                            sourceSize.width: 96
                            sourceSize.height: 96
                            readonly property real glyphSize: tile.primary && launcher.wide
                                ? Math.max(42, Math.min(home.availableWidth * 0.05, 80)) : 28
                            Layout.preferredWidth: glyphSize
                            Layout.preferredHeight: glyphSize
                            Layout.minimumWidth: glyphSize
                            Layout.minimumHeight: glyphSize
                            fillMode: Image.PreserveAspectFit
                            Layout.alignment: Qt.AlignHCenter
                            opacity: tile.enabled ? 1 : 0.55
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.alignment: Qt.AlignVCenter
                            spacing: 4
                            Label {
                                Layout.fillWidth: true
                                text: tile.text
                                color: tile.enabled ? metrics.text : metrics.secondaryText
                                font.pixelSize: metrics.titleSize + (home.compact ? 1 : 4)
                                font.bold: true
                                horizontalAlignment: tile.primary ? Text.AlignHCenter : Text.AlignLeft
                                elide: Text.ElideRight
                            }
                            Label {
                                Layout.fillWidth: true
                                text: tile.modelData.detail + (tile.enabled ? "" : "\n需要管理员权限")
                                color: metrics.secondaryText
                                font.pixelSize: metrics.captionSize
                                horizontalAlignment: tile.primary ? Text.AlignHCenter : Text.AlignLeft
                                wrapMode: Text.Wrap
                            }
                        }
                        Label {
                            visible: tile.primary
                            Layout.alignment: Qt.AlignHCenter
                            padding: metrics.controlPadding
                            Layout.minimumHeight: metrics.controlHeight
                            verticalAlignment: Text.AlignVCenter
                            text: "进入工作台"
                            font.pixelSize: metrics.bodySize
                            font.bold: true
                            color: metrics.dark ? "#061826" : "#ffffff"
                            background: Rectangle {
                                radius: metrics.controlRadius
                                color: metrics.dark ? "#52d7f1" : "#1467bf"
                            }
                        }
                    }
                }
            }
        }
        Item { id: bottomInset; Layout.preferredHeight: metrics.gap }
    }
}
