// 作者 Liangjie，2026-11-26。运行配置按元数据生成表单，保存前统一校验。
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "common"

Rectangle {
    id: page
    property bool operationsAllowed: true
    property bool touchMode: false
    property var fields: []
    property var edits: ({})
    property string feedback: ""
    property Item focusedInput
    property Item saveHost
    signal saveRequested(var edits)
    signal resetRequested()
    signal themePreview(string theme)
    signal browseRequested(string key, bool directory, string currentPath)
    UiMetrics { id: metrics; touch: page.touchMode }
    KeyboardAvoidance {
        id: keyboard
        target: page
        enabled: page.visible
        onInsetChanged: Qt.callLater(page.revealInput)
    }
    color: metrics.surface
    onFieldsChanged: edits = ({})

    readonly property bool simulatedPowerSelected: Boolean(
        edits["power_supply/simulationEnabled"]
        ?? fields.find(field => field.key === "power_supply/simulationEnabled")?.value)

    function sectionIcon(path) {
        const svg = '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24">'
                  + '<path d="' + path + '" fill="none" stroke="' + metrics.text
                  + '" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"/></svg>'
        return "data:image/svg+xml," + encodeURIComponent(svg)
    }

    component ConfigGroup: Frame {
        id: group
        property var definitions: []
        property string heading: ""
        property string hint: ""
        property string iconName: ""
        property url iconSource: iconName.length ? "../icons/" + iconName : ""
        visible: definitions.length > 0
        padding: 1
        background: IndustrialSurface { touchMode: page.touchMode; inset: true }
        contentItem: ColumnLayout {
            spacing: 0
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: Math.max(metrics.controlHeight, header.implicitHeight + metrics.gap)
                color: metrics.card
                RowLayout {
                    id: header
                    anchors.fill: parent
                    anchors.leftMargin: metrics.gap
                    anchors.rightMargin: metrics.gap
                    spacing: metrics.controlSpacing
                    Image {
                        source: group.iconSource
                        Layout.preferredWidth: metrics.controlIconSize
                        Layout.preferredHeight: metrics.controlIconSize
                    }
                    Label {
                        Layout.fillWidth: true
                        text: group.heading
                        color: metrics.text
                        font.bold: true
                    }
                    Label {
                        visible: group.hint.length > 0
                        text: group.hint
                        color: metrics.secondaryText
                        font.pixelSize: metrics.captionSize
                    }
                }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: metrics.border }
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.margins: metrics.gap
                spacing: metrics.controlSpacing
                Repeater {
                    model: group.definitions
                    SettingsField {
                        enabled: page.operationsAllowed
                        required property var modelData
                        Layout.fillWidth: true
                        definition: modelData
                        visible: (definition.key !== "power_supply/simulationScenario"
                            && definition.key !== "power_supply/simulationRiseMs") || page.simulatedPowerSelected
                        touchMode: page.touchMode
                        currentValue: page.edits[definition.key] ?? definition.value
                        onValueEdited: value => page.edit(definition.key, value)
                        onEditorFocused: editor => {
                            page.focusedInput = editor
                            Qt.callLater(page.revealInput)
                        }
                        onBrowseRequested: page.browseRequested(definition.key, definition.directory, String(currentValue ?? ""))
                    }
                }
            }
        }
    }

    function revealInput() {
        if (page.visible && focusedInput?.activeFocus)
            keyboard.reveal(focusedInput, list.contentItem as Flickable)
    }

    function edit(key, value) {
        edits = Object.assign({}, edits, { [key]: value })
        feedback = ""
        if (key === "system_config/theme")
            themePreview(value)
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: metrics.gap
        anchors.bottomMargin: metrics.gap + keyboard.inset
        spacing: metrics.gap
        RowLayout {
            id: inlineActions
            visible: !page.saveHost
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: page.operationsAllowed && Object.keys(page.edits).length === 0
                                        ? "修改配置后可保存" : ""
                color: metrics.secondaryText
                wrapMode: Text.WrapAnywhere
            }
            IndustrialButton {
                objectName: "saveSettingsButton"
                parent: page.saveHost || inlineActions
                touchMode: page.touchMode
                primary: true
                visible: page.operationsAllowed
                text: "保存"
                icon.source: "../icons/check.svg"
                enabled: Object.keys(page.edits).length > 0
                Layout.minimumHeight: metrics.controlHeight
                onClicked: {
                    Qt.inputMethod.hide()
                    page.saveRequested(page.edits)
                }
            }
        }
        ScrollView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            onHeightChanged: Qt.callLater(page.revealInput)

            ColumnLayout {
                width: list.availableWidth
                spacing: metrics.gap
                GridLayout {
                    Layout.fillWidth: true
                    // 左右两栏按带说明后的高度配平，避免一栏溢出、另一栏大片留白。
                    columns: width > 880 ? 2 : 1
                    columnSpacing: metrics.gap
                    rowSpacing: metrics.gap
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        Layout.preferredWidth: 1
                        Layout.alignment: Qt.AlignTop
                        spacing: metrics.gap
                        ConfigGroup {
                            Layout.fillWidth: true
                            heading: "程控电源"
                            hint: "所有工位共用一台程控电源"
                            iconSource: page.sectionIcon("M12 3v8M7 6a8 8 0 1 0 10 0")
                            definitions: page.fields.filter(entry => entry.group === "程控电源")
                        }
                        ConfigGroup {
                            Layout.fillWidth: true
                            heading: "设备通信"
                            iconSource: page.sectionIcon("M9 3h6v5H9zM3 16h6v5H3zM15 16h6v5h-6zM12 8v4m-6 4v-4h12v4")
                            definitions: page.fields.filter(entry => entry.group === "设备通信")
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        Layout.preferredWidth: 1
                        Layout.alignment: Qt.AlignTop
                        spacing: metrics.gap
                        ConfigGroup {
                            Layout.fillWidth: true
                            heading: "历史归档"
                            iconName: "tab-report.svg"
                            definitions: page.fields.filter(entry => entry.group === "历史归档")
                        }
                        ConfigGroup {
                            Layout.fillWidth: true
                            heading: "应用行为"
                            iconName: "home-gear.svg"
                            definitions: page.fields.filter(entry => entry.group === "应用行为"
                                && entry.key !== "system_config/lockIntervalSeconds"
                                && entry.key !== "system_config/language")
                        }
                        ConfigGroup {
                            Layout.fillWidth: true
                            heading: "报告存储"
                            iconSource: page.sectionIcon("M3 19V5h6l2 3h9v3M3 19l4-8h15l-4 8z")
                            definitions: page.fields.filter(entry => entry.key === "system_config/report_output_dir")
                        }
                    }
                }
            }
        }
    }
}
