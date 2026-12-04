// 作者 Liangjie，2026-11-26。设置子页由同一 QML 页面栈管理。
import QtQuick
import QtQuick.Layouts
import "common"

Rectangle {
    id: page
    property bool operationsAllowed: true
    property bool touchMode: false
    property var information: []
    signal sectionRequested(int section)
    UiMetrics { id: metrics; touch: page.touchMode }
    color: metrics.surface
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: metrics.gap
        spacing: metrics.gap
        RowLayout {
            Layout.fillWidth: true
            SettingsNavigation {
                id: tabs
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(46, metrics.navigationHeight)
                touchMode: page.touchMode
                onSectionRequested: section => page.sectionRequested(section)
            }
            RowLayout {
                id: saveArea
                visible: tabs.currentIndex === 0 && page.operationsAllowed
                    && page.width >= (page.touchMode ? 720 : 620)
            }
        }
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: tabs.currentIndex
            SystemConfiguration { saveHost: saveArea.visible ? saveArea : null; operationsAllowed: page.operationsAllowed; objectName: "systemConfiguration"; touchMode: page.touchMode }
            UserManagement { enabled: page.operationsAllowed; objectName: "userManagement"; touchMode: page.touchMode }
            SystemInformation { touchMode: page.touchMode; entries: page.information }
        }
    }
}
