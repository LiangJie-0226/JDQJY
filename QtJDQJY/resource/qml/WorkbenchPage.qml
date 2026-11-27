// 作者 Liangjie，2026-11-26。工位列表独立滚动，试验操作栏固定在顶部。
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "common"

Rectangle {
    id: page
    property bool touchMode: false
    property bool configurationOpen: false
    property var stationSummary: []
    UiMetrics { id: metrics; touch: page.touchMode }
    color: metrics.surface

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: metrics.gap
        spacing: metrics.gap
        WorkbenchToolbar {
            objectName: "workbenchToolbar"
            Layout.fillWidth: true
            Layout.preferredHeight: implicitHeight
            touchMode: page.touchMode
        }
        WorkstationOverview {
            objectName: "workstationOverview"
            Layout.fillWidth: true
            Layout.fillHeight: true
            touchMode: page.touchMode
        }
    }

    Popup {
        id: configurationPopup
        parent: Overlay.overlay
        anchors.centerIn: parent
        visible: page.visible && page.configurationOpen
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        padding: 1
        width: Math.min(page.touchMode ? 800 : 720, Math.max(0, parent.width - 32))
        height: Math.min(configuration.implicitHeight + topPadding + bottomPadding,
                         Math.max(0, parent.height - 32))
        Overlay.modal: Rectangle { color: "#9908111f" }
        background: IndustrialSurface { touchMode: page.touchMode; color: metrics.surface }
        onClosed: {
            if (page.configurationOpen)
                configuration.cancelRequested()
        }
        contentItem: SlotConfiguration {
            id: configuration
            objectName: "slotConfiguration"
            touchMode: page.touchMode
        }
    }
}
