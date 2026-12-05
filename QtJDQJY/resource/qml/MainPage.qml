// 作者 Liangjie，2026-11-26。页面切换保留工作台和各业务页的实例。
import QtQuick
import QtQuick.Layouts
import "common"

Rectangle {
    id: shell
    property bool touchMode: false
    property int currentPage: 0
    property bool homeOpen: true
    // 小屏是否紧凑取决于可用尺寸，鼠标和触摸操作使用同一布局规则。
    readonly property bool compactScreen: metrics.compactViewport(width, height)
    readonly property int outerMargin: Math.round(Math.max(6, Math.min(width * 0.006, 12)))
    UiMetrics { id: metrics; touch: shell.touchMode }
    gradient: Gradient {
        GradientStop { position: 0; color: metrics.canvas }
        GradientStop { position: 1; color: metrics.canvasBottom }
    }

    IndustrialSurface {
        id: outerCard
        objectName: "mainOuterCard"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.topMargin: shell.outerMargin
        anchors.bottomMargin: shell.outerMargin
        width: Math.max(0, shell.width - 2 * shell.outerMargin)
        radius: 12
        touchMode: shell.touchMode
        gradient: Gradient {
            GradientStop { position: 0; color: metrics.canvas }
            GradientStop { position: 1; color: metrics.canvasBottom }
        }
        border.width: 1
    }

    ColumnLayout {
        anchors.fill: outerCard
        anchors.margins: 1
        spacing: 0
        MainHeader {
            id: header
            objectName: "mainHeader"
            Layout.fillWidth: true
            Layout.preferredHeight: shell.homeOpen ? (shell.compactScreen ? 54 : 72)
                : shell.compactScreen ? (shell.touchMode ? 56 : 46) : shell.touchMode ? 68 : 50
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
                    HistoryReports { id: historyPage; operationsAllowed: header.loggedIn; objectName: "historyPage"; touchMode: shell.touchMode }
                    RelayModels { id: modelsPage; operationsAllowed: header.loggedIn; objectName: "modelsPage"; touchMode: shell.touchMode }
                    TestCases { id: casesPage; operationsAllowed: header.loggedIn; objectName: "testCasesPage"; touchMode: shell.touchMode }
                    SettingsPage { operationsAllowed: header.loggedIn && header.settingsAllowed; id: settingsPage; objectName: "settingsPage"; touchMode: shell.touchMode }
                    CommunicationLog { operationsAllowed: header.loggedIn; objectName: "communicationLogPage"; touchMode: shell.touchMode }
                }
            }
            MainStatus {
                objectName: "mainStatus"
                Layout.preferredHeight: shell.homeOpen ? 36 : implicitHeight
                pageMessage: shell.homeOpen ? "" : ({ 1: historyPage.feedback, 2: modelsPage.feedback, 3: casesPage.feedback, 4: settingsPage.feedback })[shell.currentPage] || ""
                Layout.fillWidth: true
                touchMode: shell.touchMode
                bottomCornerRadius: Math.max(0, outerCard.radius - outerCard.border.width)
                connectedStations: workbench.stationSummary.length > 0
                                   ? workbench.stationSummary.filter(item => item.stateKey !== "offline").length : -1
            }
        }
    }
}
