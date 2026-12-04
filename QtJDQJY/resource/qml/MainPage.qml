// 作者 Liangjie，2026-11-26。页面切换保留工作台和各业务页的实例。
import QtQuick
import QtQuick.Layouts
import "common"

Rectangle {
    id: shell
    property bool touchMode: false
    property int currentPage: 0
    property bool homeOpen: true
    readonly property bool workbenchOverviewOpen: !homeOpen && currentPage === 0
    readonly property bool framed: homeOpen || workbenchOverviewOpen
    // 小屏是否紧凑取决于可用尺寸，鼠标和触摸操作使用同一布局规则。
    readonly property bool compactScreen: metrics.compactViewport(width, height)
    readonly property bool compactWorkbench: workbenchOverviewOpen && compactScreen
    readonly property int outerMargin: !framed ? 0 : compactScreen ? 8 : width < 1200 ? 14 : 22
    UiMetrics { id: metrics; touch: shell.touchMode }
    color: metrics.canvas

    IndustrialSurface {
        id: outerCard
        objectName: "mainOuterCard"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.topMargin: shell.outerMargin
        anchors.bottomMargin: shell.outerMargin
        width: shell.framed ? Math.max(0, Math.min(1440, shell.width - 2 * shell.outerMargin)) : shell.width
        radius: shell.framed ? 11 : 0
        touchMode: shell.touchMode
        color: metrics.canvas
        border.width: shell.framed ? 1 : 0
    }

    ColumnLayout {
        anchors.fill: outerCard
        anchors.margins: shell.framed ? 1 : 0
        spacing: 0
        MainHeader {
            id: header
            objectName: "mainHeader"
            Layout.fillWidth: true
            Layout.preferredHeight: shell.compactScreen ? (shell.touchMode ? 56 : 46) : shell.touchMode ? 68 : 50
            touchMode: shell.touchMode
            currentPage: shell.currentPage
            homeOpen: shell.homeOpen
            topCornerRadius: Math.max(0, outerCard.radius - outerCard.border.width)
            onHomeRequested: shell.homeOpen = true
        }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: 0
            spacing: 0
            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 0
                Layout.minimumHeight: 0
                clip: true
                currentIndex: shell.homeOpen ? 0 : 1
                HomePage {
                    objectName: "homePage"
                    touchMode: shell.touchMode
                    settingsAllowed: header.settingsAllowed
                    stationSummary: workbench.stationSummary
                    onPageRequested: index => header.pageRequested(index)
                }
                StackLayout {
                    currentIndex: shell.currentPage
                    WorkbenchPage { operationsAllowed: header.loggedIn; id: workbench; objectName: "workbenchPage"; touchMode: shell.touchMode }
                    HistoryReports { operationsAllowed: header.loggedIn; objectName: "historyPage"; touchMode: shell.touchMode }
                    RelayModels { operationsAllowed: header.loggedIn; objectName: "modelsPage"; touchMode: shell.touchMode }
                    TestCases { operationsAllowed: header.loggedIn; objectName: "testCasesPage"; touchMode: shell.touchMode }
                    SettingsPage { operationsAllowed: header.loggedIn && header.settingsAllowed; id: settingsPage; objectName: "settingsPage"; touchMode: shell.touchMode }
                    CommunicationLog { operationsAllowed: header.loggedIn; objectName: "communicationLogPage"; touchMode: shell.touchMode }
                }
            }
            MainStatus {
                objectName: "mainStatus"
                Layout.fillWidth: true
                touchMode: shell.touchMode
                bottomCornerRadius: shell.framed
                    ? Math.max(0, outerCard.radius - outerCard.border.width) : 0
                connectedStations: workbench.stationSummary.length > 0
                                   ? workbench.stationSummary.filter(item => item.stateKey !== "offline").length : -1
            }
        }
    }
}
