// 作者 Liangjie，2026-11-26。预览展示已关联案例，编辑时可配置执行指标。
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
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
    signal linkChanged(int caseId, bool linked)
    signal caseSelected(int caseId)
    signal metricChanged(int bit, bool checked)
    UiMetrics { id: metrics; touch: page.touchMode }
    contentWidth: availableWidth
    clip: true
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

    ColumnLayout {
        width: page.availableWidth
        spacing: metrics.gap
        Repeater {
            model: page.linkedCases.length + (page.readOnly ? 0 : page.availableCases.length)
            delegate: RowLayout {
                id: entry
                required property int index
                readonly property bool linked: index < page.linkedCases.length
                readonly property var option: linked ? page.linkedCases[index]
                    : page.availableCases[index - page.linkedCases.length]
                Layout.fillWidth: true
                IndustrialCheckBox {
                    enabled: !page.readOnly
                    touchMode: page.touchMode
                    Layout.fillWidth: true
                    text: entry.option?.label || ""
                    checked: entry.linked
                    onToggled: if (entry.option) page.linkChanged(entry.option.caseId, checked)
                }
                IndustrialButton {
                    visible: !page.readOnly && entry.linked
                    touchMode: page.touchMode
                    text: "指标"
                    selected: entry.option?.caseId === page.selectedCase
                    onClicked: if (entry.option) page.caseSelected(entry.option.caseId)
                }
            }
        }
        Label {
            Layout.fillWidth: true
            visible: !page.readOnly || page.linkedCases.length === 0
            wrapMode: Text.Wrap
            text: page.readOnly ? "暂无关联案例"
                  : page.selectedCase > 0 ? "勾选此案例执行的测试指标" : "请先勾选关联案例"
            color: metrics.secondaryText
        }
        Repeater {
            model: page.readOnly ? [] : page.metricRows
            IndustrialCheckBox {
                enabled: !page.readOnly
                touchMode: page.touchMode
                required property var modelData
                Layout.fillWidth: true
                Layout.minimumHeight: metrics.controlHeight
                text: modelData.label
                checked: modelData.selected
                onToggled: page.metricChanged(modelData.bit, checked)
            }
        }
    }
}
