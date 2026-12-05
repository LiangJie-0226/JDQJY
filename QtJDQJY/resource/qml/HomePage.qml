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
    readonly property int pageInset: Math.round(Math.max(12, Math.min(availableWidth * 0.02, 32)))
    readonly property bool desktop: availableWidth > 880
    readonly property bool compact: metrics.compactViewport(availableWidth, availableHeight)
    readonly property bool shortNarrow: availableWidth > 620 && availableWidth <= 880 && availableHeight < 540
    signal pageRequested(int index)
    UiMetrics { id: metrics; touch: home.touchMode }
    contentWidth: availableWidth
    contentHeight: dashboard.height
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical.policy: contentHeight > availableHeight ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
    clip: true

    ColumnLayout {
        id: dashboard
        width: Math.max(0, home.availableWidth - 2 * home.pageInset)
        x: Math.max(0, (home.availableWidth - width) / 2)
        height: Math.max(home.availableHeight, launcher.implicitHeight + 2 * home.pageInset
                         + (statusPanel.visible ? statusPanel.implicitHeight + spacing : 0))
        spacing: home.shortNarrow ? 8 : Math.round(Math.max(12, Math.min(home.availableWidth * 0.014, 24)))
        Item { Layout.preferredHeight: Math.max(0, home.pageInset - dashboard.spacing) }
        IndustrialPanel {
            id: statusPanel
            Layout.fillWidth: true
            Layout.fillHeight: false
            Layout.maximumHeight: implicitHeight
            padding: home.availableHeight < 560 ? 10 : 20
            background: Rectangle { radius: 10; color: metrics.surface; border.color: metrics.border }
            touchMode: home.touchMode
            visible: home.stationSummary.length > 0

            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                Layout.bottomMargin: home.availableHeight < 560 ? 0 : 6
                Label {
                    Layout.fillWidth: true
                    text: "工位状态"
                    color: metrics.text
                    font.bold: true
                    font.pixelSize: home.availableHeight < 560 ? 16 : 20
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
                    spacing: 8
                    readonly property int tileHeight: home.availableHeight < 560 ? 50 : 76
                    readonly property int rowCount: Math.ceil(home.stationSummary.length / columns)
                    Layout.preferredHeight: rowCount * tileHeight + Math.max(0, rowCount - 1) * spacing
                    readonly property int columns: home.desktop ? 8 : width >= 300 ? 4 : 2
                    Repeater {
                        model: home.stationSummary
                        IndustrialSurface {
                            id: station
                            required property var modelData
                            objectName: "homeStationTile"
                            width: Math.floor((stations.width - (stations.columns - 1) * stations.spacing) / stations.columns)
                            height: stations.tileHeight
                            touchMode: home.touchMode
                            inset: false
                            Column {
                                anchors.centerIn: parent
                                spacing: home.availableHeight < 560 ? 3 : 6
                                Label {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: String(station.modelData.slotIndex + 1).padStart(2, "0")
                                    color: metrics.text
                                    font.pixelSize: home.availableHeight < 560 ? 16 : 19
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
        Item {
            id: launcher
            Layout.fillWidth: true
            Layout.fillHeight: true
            readonly property bool wide: home.desktop
            readonly property int columns: wide ? 3 : home.availableWidth > 520 ? 2 : 1
            readonly property int rowCount: wide ? 2 : Math.ceil(4 / columns)
            readonly property int primaryHeight: home.shortNarrow ? 108 : home.availableHeight < 560 ? 132 : 144
            readonly property int rowSpacing: dashboard.spacing
            readonly property int columnSpacing: dashboard.spacing
            readonly property int minimumCardHeight: home.touchMode ? 102 : 94
            implicitHeight: wide ? rowCount * minimumCardHeight + (rowCount - 1) * rowSpacing
                                 : primaryHeight + rowCount * (minimumCardHeight + rowSpacing)
            readonly property real cardHeight: wide ? (height - rowSpacing) / 2
                : (height - primaryHeight - rowCount * rowSpacing) / rowCount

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
                    readonly property bool compactPrimary: primary && width >= 220 && height < 210
                    readonly property bool horizontalContent: !primary || compactPrimary
                    objectName: "homeLauncher" + index
                    readonly property int row: primary ? 0 : launcher.wide ? Math.floor((index - 1) / 2)
                        : Math.floor((index - 1) / launcher.columns)
                    readonly property int column: primary ? 0 : launcher.wide ? 1 + (index - 1) % 2
                        : (index - 1) % launcher.columns
                    readonly property real columnWidth: (launcher.width - (launcher.columns - 1) * launcher.columnSpacing) / launcher.columns
                    width: primary && !launcher.wide ? launcher.width : columnWidth
                    height: primary ? (launcher.wide ? launcher.height : launcher.primaryHeight) : launcher.cardHeight
                    x: column * (columnWidth + launcher.columnSpacing)
                    y: primary ? 0 : launcher.wide ? row * (launcher.cardHeight + launcher.rowSpacing)
                        : launcher.primaryHeight + launcher.rowSpacing + row * (launcher.cardHeight + launcher.rowSpacing)
                    padding: home.compact ? 12 : 18
                    topPadding: primary && launcher.wide ? Math.max(padding, height * 0.07) : padding
                    bottomPadding: primary && launcher.wide ? Math.max(padding, height * 0.13) : padding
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
                                color: !metrics.dark ? metrics.card : tile.index === 0 ? "#244079" : "#172d52"
                            }
                            GradientStop {
                                position: 1
                                color: !metrics.dark ? (tile.index === 0 ? "#e0effd" : metrics.surface)
                                       : tile.index === 0 ? "#1c3470" : "#0f1f3b"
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
                        columns: tile.horizontalContent ? 2 : 1
                        columnSpacing: 12
                        rowSpacing: tile.primary && launcher.wide ? Math.max(6, (tile.availableHeight - 215) / 3) : 6
                        width: tile.availableWidth
                        Image {
                            source: "../icons/" + tile.modelData.icon
                            sourceSize.width: 96
                            sourceSize.height: 96
                            readonly property real glyphSize: tile.primary && launcher.wide
                                ? Math.max(42, Math.min(80, home.availableWidth * 0.05, tile.height * 0.22))
                                : launcher.wide ? 50 : 36
                            Layout.row: 0
                            Layout.column: 0
                            Layout.rowSpan: tile.compactPrimary ? 2 : 1
                            Layout.preferredWidth: glyphSize
                            Layout.preferredHeight: glyphSize
                            Layout.minimumWidth: glyphSize
                            Layout.minimumHeight: glyphSize
                            fillMode: Image.PreserveAspectFit
                            Layout.alignment: Qt.AlignHCenter
                            opacity: tile.enabled ? 1 : 0.55
                        }
                        ColumnLayout {
                            Layout.row: tile.horizontalContent ? 0 : 1
                            Layout.column: tile.horizontalContent ? 1 : 0
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.alignment: Qt.AlignVCenter
                            spacing: 4
                            Label {
                                Layout.fillWidth: true
                                text: tile.text
                                color: tile.enabled ? metrics.text : metrics.secondaryText
                                font.pixelSize: home.compact ? 20 : 25
                                font.bold: true
                                horizontalAlignment: tile.horizontalContent ? Text.AlignLeft : Text.AlignHCenter
                                elide: Text.ElideRight
                            }
                            Label {
                                Layout.fillWidth: true
                                visible: tile.height >= 112
                                text: tile.modelData.detail + (tile.enabled ? "" : "\n需要管理员权限")
                                color: metrics.secondaryText
                                font.pixelSize: metrics.captionSize
                                horizontalAlignment: tile.horizontalContent ? Text.AlignLeft : Text.AlignHCenter
                                wrapMode: Text.Wrap
                            }
                        }
                        Label {
                            visible: tile.primary
                            Layout.row: tile.compactPrimary ? 1 : 2
                            Layout.column: tile.compactPrimary ? 1 : 0
                            Layout.alignment: tile.compactPrimary ? Qt.AlignLeft : Qt.AlignHCenter
                            padding: metrics.controlPadding
                            leftPadding: 14
                            rightPadding: 14
                            Layout.minimumHeight: home.touchMode ? metrics.controlHeight : 42
                            verticalAlignment: Text.AlignVCenter
                            text: "进入工作台"
                            font.pixelSize: metrics.bodySize
                            font.bold: true
                            color: metrics.colors.highlightedText
                            background: Rectangle {
                                radius: metrics.controlRadius
                                color: metrics.accent
                            }
                        }
                    }
                }
            }
        }
        Item { Layout.preferredHeight: Math.max(0, home.pageInset - dashboard.spacing) }
    }
}
