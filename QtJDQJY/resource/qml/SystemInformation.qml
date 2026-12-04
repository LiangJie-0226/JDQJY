// 作者 Liangjie，2026-11-26。系统信息随内容区宽度重排。
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "common"

ScrollView {
    id: page
    property bool touchMode: false
    property var entries: []
    UiMetrics { id: metrics; touch: page.touchMode }
    contentWidth: availableWidth
    clip: true
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

    ColumnLayout {
        width: page.availableWidth
        spacing: metrics.gap
        IndustrialPanel {
            Layout.fillWidth: true
            touchMode: page.touchMode
            heading: "系统信息"
            iconName: "nav-about.svg"
            Repeater {
                model: page.entries.concat([{label: "当前界面尺寸",
                    value: Math.round(page.Window.width) + " × " + Math.round(page.Window.height)}])
                delegate: Frame {
                    id: row
                    required property var modelData
                    Layout.fillWidth: true
                    background: IndustrialSurface { touchMode: page.touchMode; inset: true }
                    contentItem: GridLayout {
                        id: fields
                        columns: width > 520 ? 2 : 1
                        columnSpacing: metrics.gap
                        Label {
                            Layout.fillWidth: fields.columns === 1
                            Layout.minimumWidth: 0
                            Layout.preferredWidth: fields.columns === 2 ? 150 : -1
                            text: row.modelData.label
                            color: metrics.text
                            font.bold: true
                            wrapMode: Text.Wrap
                        }
                        Frame {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            padding: metrics.gap
                            background: IndustrialSurface { touchMode: page.touchMode; inset: true }
                            contentItem: Label {
                                text: row.modelData.value
                                color: metrics.text
                                font.pixelSize: metrics.bodySize
                                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                            }
                        }
                    }
                }
            }
        }
    }
}
