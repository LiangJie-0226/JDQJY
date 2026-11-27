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
    readonly property bool compact: height < 450
    signal pageRequested(int index)
    signal logRequested()
    UiMetrics { id: metrics; touch: home.touchMode }
    contentWidth: availableWidth
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

    ColumnLayout {
        width: Math.max(0, home.availableWidth - 2 * (home.compact ? 8 : 16))
        x: (home.availableWidth - width) / 2
        spacing: home.compact ? 10 : 18
        Item { Layout.preferredHeight: home.compact ? 0 : 10 }
        IndustrialPanel {
            id: statusPanel
            Layout.preferredWidth: Math.min(950, parent.width)
            Layout.maximumWidth: parent.width
            Layout.alignment: Qt.AlignHCenter
            touchMode: home.touchMode
            heading: !inlineHeading && !home.compact ? "工位状态" : ""
            visible: home.stationSummary.length > 0
            readonly property bool inlineHeading: availableWidth >= 840

            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                Label {
                    visible: statusPanel.inlineHeading
                    text: "工位状态"
                    color: metrics.text
                    font.bold: true
                    font.pixelSize: metrics.bodySize
                }
                Rectangle { visible: statusPanel.inlineHeading; implicitWidth: 1; implicitHeight: 30; color: metrics.border }
                Flow {
                    id: stations
                    objectName: "homeStationStrip"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    spacing: 6
                    readonly property int columns: width >= 608 ? 8 : width >= 300 ? 4 : 2
                    Repeater {
                        model: home.stationSummary
                        IndustrialSurface {
                            id: station
                            required property var modelData
                            objectName: "homeStationTile"
                            width: Math.floor((stations.width - (stations.columns - 1) * stations.spacing) / stations.columns)
                            height: home.compact ? 46 : 60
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
                                    stateKey: station.modelData.stateKey
                                    indicatorOnly: true
                                }
                            }
                        }
                    }
                }
            }
        }
        Flow {
            id: launcher
            Layout.fillWidth: true
            spacing: 14
            function tileWidth(index) {
                const count = width >= 590 ? (index < 3 ? 3 : 2) : width >= 440 ? 2 : 1
                return Math.floor((width - (count - 1) * spacing) / count)
            }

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
                    width: launcher.tileWidth(index)
                    height: home.compact ? 100 : launcher.width < 590 ? 142
                            : Math.max(155, Math.min(250, (home.height - 205) / 2))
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
                            visible: !home.compact && tile.enabled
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
                        columns: 1
                        columnSpacing: 20
                        rowSpacing: 6
                        Image {
                            source: "../icons/" + tile.modelData.icon
                            sourceSize.width: 96
                            sourceSize.height: 96
                            Layout.preferredWidth: home.compact ? 28 : 60
                            Layout.preferredHeight: Layout.preferredWidth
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
                                horizontalAlignment: Text.AlignHCenter
                            }
                            Label {
                                Layout.fillWidth: true
                                text: tile.enabled ? tile.modelData.detail : "需要管理员权限"
                                color: metrics.secondaryText
                                font.pixelSize: metrics.captionSize
                                horizontalAlignment: Text.AlignHCenter
                                wrapMode: Text.Wrap
                            }
                        }
                    }
                }
            }
        }
        IndustrialButton {
            Layout.alignment: Qt.AlignRight
            objectName: "homeCommunicationLog"
            touchMode: home.touchMode
            text: "通信日志"
            icon.source: "../icons/tab-report.svg"
            onClicked: home.logRequested()
        }
        Item { Layout.preferredHeight: 10 }
    }
}
