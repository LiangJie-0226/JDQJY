// 作者 Liangjie，2026-11-26。设置子页由同一 QML 页面栈管理。
import QtQuick
import QtQuick.Layouts
import "common"

Rectangle {
    id: page
    property bool operationsAllowed: true
    property bool touchMode: false
    property var information: []
    readonly property string feedback: tabs.currentIndex === 0 ? configuration.feedback
                                     : tabs.currentIndex === 1 && !users.form ? users.feedback : ""
    signal sectionRequested(int section)
    UiMetrics { id: metrics; touch: page.touchMode }
    color: metrics.surface
    IndustrialSurface {
        id: settingsFrame
        anchors.fill: parent
        anchors.margins: metrics.gap
        touchMode: page.touchMode
        inset: true
    }
    ColumnLayout {
        anchors.fill: settingsFrame
        anchors.margins: metrics.gap
        spacing: metrics.gap
        IndustrialSurface {
            Layout.fillWidth: true
            implicitHeight: toolbar.implicitHeight + 2 * toolbarInset
            readonly property int toolbarInset: metrics.gap
            color: metrics.card
            border.width: 1
            radius: 8
            touchMode: page.touchMode
            GridLayout {
                id: toolbar
                anchors.fill: parent
                anchors.margins: parent.toolbarInset
                columns: width >= (page.touchMode ? 720 : 620) ? 2 : 1
                columnSpacing: metrics.gap
                rowSpacing: metrics.gap

                SettingsNavigation {
                    id: tabs
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.preferredHeight: metrics.navigationHeight
                    touchMode: page.touchMode
                    onSectionRequested: section => page.sectionRequested(section)
                }
                Item {
                    // 预留保存按钮空间，切换页签时保持工具栏尺寸。
                    Layout.alignment: Qt.AlignRight
                    implicitWidth: page.touchMode ? 130 : 100
                    implicitHeight: metrics.navigationHeight
                    RowLayout {
                        id: saveArea
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        visible: tabs.currentIndex === 0 && page.operationsAllowed
                    }
                }
            }
        }
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: tabs.currentIndex
            SystemConfiguration { id: configuration; saveHost: saveArea; operationsAllowed: page.operationsAllowed; objectName: "systemConfiguration"; touchMode: page.touchMode }
            UserManagement { id: users; enabled: page.operationsAllowed; objectName: "userManagement"; touchMode: page.touchMode }
            SystemInformation { touchMode: page.touchMode; entries: page.information }
        }
    }
}
