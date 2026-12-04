// 作者 Liangjie，2026-11-26。案例关联和指标选择分开展示，窄屏时按顺序排列。
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "common"

ScrollView {
    id: page
    property bool touchMode: false
    property bool readOnly: false
    property var linkedCases: []
    property var availableCases: []
    property var metricRows: []
    property int selectedCase: -1
    readonly property var currentCase: linkedCases.find(option => option.caseId === selectedCase)
    readonly property bool split: availableWidth >= (touchMode ? 650 : 540)
    signal linkChanged(int caseId, bool linked)
    signal caseSelected(int caseId)
    signal metricChanged(int bit, bool checked)
    UiMetrics { id: metrics; touch: page.touchMode }

    contentWidth: availableWidth
    clip: true
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

    component PanelTitle: Label {
        Layout.fillWidth: true
        color: metrics.text
        font.pixelSize: metrics.titleSize
        font.bold: true
        wrapMode: Text.Wrap
    }

    GridLayout {
        width: page.availableWidth
        columns: page.split ? 2 : 1
        columnSpacing: metrics.gap
        rowSpacing: metrics.gap

        Frame {
            Layout.fillWidth: !page.split
            Layout.preferredWidth: page.split ? Math.round(parent.width * 0.34) : -1
            Layout.alignment: Qt.AlignTop
            padding: metrics.gap
            background: IndustrialSurface { touchMode: page.touchMode }

            contentItem: ColumnLayout {
                spacing: metrics.gap
                PanelTitle { text: "案例列表" }

                Repeater {
                    model: page.linkedCases.length + (page.readOnly ? 0 : page.availableCases.length)
                    delegate: Frame {
                        id: entry
                        required property int index
                        readonly property bool linked: index < page.linkedCases.length
                        readonly property var option: linked ? page.linkedCases[index]
                            : page.availableCases[index - page.linkedCases.length]
                        Layout.fillWidth: true
                        padding: 3
                        background: IndustrialSurface {
                            touchMode: page.touchMode
                            highlighted: entry.option?.caseId === page.selectedCase
                        }
                        contentItem: RowLayout {
                            spacing: 0
                            IndustrialCheckBox {
                                visible: !page.readOnly
                                touchMode: page.touchMode
                                Accessible.name: "关联" + (entry.option?.label || "")
                                checked: entry.linked
                                onToggled: if (entry.option) page.linkChanged(entry.option.caseId, checked)
                            }
                            ItemDelegate {
                                id: caseButton
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                Layout.minimumHeight: metrics.controlHeight
                                enabled: entry.linked
                                Accessible.name: entry.option?.label || ""
                                background: Rectangle {
                                    color: "transparent"
                                    radius: metrics.controlRadius
                                    border.color: metrics.accent
                                    border.width: caseButton.visualFocus ? 1 : 0
                                }
                                contentItem: ColumnLayout {
                                    spacing: 2
                                    Label {
                                        Layout.fillWidth: true
                                        text: entry.option?.label || ""
                                        color: metrics.text
                                        font.pixelSize: metrics.bodySize
                                        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                    }
                                    Label {
                                        visible: entry.linked
                                        Layout.fillWidth: true
                                        text: entry.option?.metricLabels?.length
                                            ? entry.option.metricLabels.join("、") : "未配置测试指标"
                                        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                        color: metrics.secondaryText
                                        font.pixelSize: metrics.captionSize
                                    }
                                }
                                onClicked: if (entry.option) page.caseSelected(entry.option.caseId)
                            }
                        }
                    }
                }
                Label {
                    visible: page.linkedCases.length === 0 && (page.readOnly || page.availableCases.length === 0)
                    text: "暂无关联案例"
                    color: metrics.secondaryText
                }
            }
        }

        Frame {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.alignment: Qt.AlignTop
            padding: metrics.gap
            background: IndustrialSurface { touchMode: page.touchMode }

            contentItem: ColumnLayout {
                spacing: metrics.gap
                PanelTitle { text: page.currentCase?.label || "测试指标" }
                Label {
                    Layout.fillWidth: true
                    text: !page.currentCase ? "请先关联案例"
                        : page.currentCase.metricCount > 0 ? "已选 " + page.currentCase.metricCount + " 项"
                        : "未配置测试指标"
                    color: metrics.secondaryText
                    font.pixelSize: metrics.captionSize
                    wrapMode: Text.Wrap
                }
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 1
                    color: metrics.border
                }
                GridLayout {
                    Layout.fillWidth: true
                    columns: width >= (page.touchMode ? 360 : 300) ? 2 : 1
                    columnSpacing: metrics.gap
                    rowSpacing: 2
                    Repeater {
                        model: page.readOnly ? (page.currentCase?.metricLabels || []) : page.metricRows
                        delegate: IndustrialCheckBox {
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.minimumHeight: metrics.controlHeight
                            touchMode: page.touchMode
                            enabled: !page.readOnly
                            text: page.readOnly ? modelData : modelData.label
                            checked: page.readOnly || modelData.selected
                            onToggled: if (!page.readOnly) page.metricChanged(modelData.bit, checked)
                        }
                    }
                }
            }
        }
    }
}
