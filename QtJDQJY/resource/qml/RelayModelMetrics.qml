// 作者 Liangjie，2026-11-26。测试项目按可用宽度切换表格或卡片，触点通道各自保存。
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "common"

Item {
    id: page
    property bool touchMode: false
    property bool compactEditor: false
    property bool readOnly: false
    property var rows: []
    property var candidates: []
    signal addRequested(int definition)
    signal removeRequested(int row)
    signal rowEdited(int row, bool enabled, bool required, string lower, string upper)
    UiMetrics { id: metrics; touch: page.touchMode }

    function currentEdits() {
        const result = []
        for (let index = 0; index < metricRows.count; ++index) {
            const row = metricRows.itemAt(index)
            if (row)
                result.push(row.edits())
        }
        return result
    }

    readonly property bool tabular: !compactEditor && list.availableWidth >= (touchMode ? 620 : 530)
    readonly property int unitWidth: Math.max(touchMode ? 48 : 38, Math.round(list.availableWidth * 0.068))
    readonly property int limitWidth: Math.round(list.availableWidth * 0.28)
    readonly property int toggleWidth: Math.max(touchMode ? 64 : 44, Math.round(list.availableWidth * 0.08))
    readonly property int rowHeight: touchMode ? 42 : 30
    readonly property int cellGap: 8

    component GridLines: Item {
        Repeater {
            model: [page.toggleWidth, 2 * page.toggleWidth,
                    2 * page.toggleWidth + page.limitWidth,
                    2 * page.toggleWidth + 2 * page.limitWidth,
                    2 * page.toggleWidth + 2 * page.limitWidth + page.unitWidth]
            delegate: Rectangle {
                required property int modelData
                x: parent.width - 4 - modelData - page.cellGap * (index + 0.5)
                required property int index
                width: 1
                height: parent.height
                color: metrics.border
            }
        }
    }

    component HeaderCell: Label {
        font.pixelSize: metrics.captionSize
        color: metrics.secondaryText
        font.bold: true
        horizontalAlignment: Text.AlignHCenter
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        Frame {
            visible: page.tabular
            Layout.fillWidth: true
            Layout.preferredHeight: page.touchMode ? 36 : 34
            leftPadding: 8
            rightPadding: 4
            topPadding: 0
            bottomPadding: 0
            background: Rectangle {
                color: metrics.card
                border.color: metrics.border
                GridLines { anchors.fill: parent }
            }
            contentItem: RowLayout {
                spacing: page.cellGap
            HeaderCell { text: "指标"; Layout.fillWidth: true; Layout.minimumWidth: 0; horizontalAlignment: Text.AlignLeft }
            HeaderCell { text: "单位"; Layout.preferredWidth: page.unitWidth; Layout.minimumWidth: page.unitWidth; Layout.maximumWidth: page.unitWidth }
            HeaderCell { text: "下限"; Layout.preferredWidth: page.limitWidth; Layout.minimumWidth: page.limitWidth; Layout.maximumWidth: page.limitWidth }
            HeaderCell { text: "上限"; Layout.preferredWidth: page.limitWidth; Layout.minimumWidth: page.limitWidth; Layout.maximumWidth: page.limitWidth }
            HeaderCell { text: "启用"; Layout.preferredWidth: page.toggleWidth; Layout.minimumWidth: page.toggleWidth; Layout.maximumWidth: page.toggleWidth }
            HeaderCell { text: "必测"; Layout.preferredWidth: page.toggleWidth; Layout.minimumWidth: page.toggleWidth; Layout.maximumWidth: page.toggleWidth }
        }
        }
        ScrollView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ColumnLayout {
                width: list.availableWidth
                spacing: page.tabular ? 0 : metrics.gap
                Repeater {
                    id: metricRows
                    model: page.rows
                    delegate: Frame {
                        id: row
                        Layout.fillWidth: true
                        required property var modelData
                        required property int index
                        function edits() {
                            return { index, enabled: active.checked, required: mandatory.checked,
                                     minimum: lower.text, maximum: upper.text }
                        }
                        function publish() {
                            page.rowEdited(index, active.checked, mandatory.checked, lower.text, upper.text)
                        }
                        padding: metrics.gap
                        leftPadding: page.tabular ? 8 : padding
                        rightPadding: page.tabular ? 4 : padding
                        topPadding: page.tabular ? 4 : padding
                        bottomPadding: page.tabular ? 4 : padding
                        background: Rectangle {
                            color: metrics.surface
                            border.color: metrics.border
                            border.width: page.tabular ? 0 : 1
                            radius: page.tabular ? 0 : metrics.controlRadius
                            GridLines { anchors.fill: parent; visible: page.tabular }
                            Rectangle { visible: page.tabular; width: 1; height: parent.height; color: metrics.border }
                            Rectangle { visible: page.tabular; anchors.right: parent.right; width: 1; height: parent.height; color: metrics.border }
                            Rectangle {
                                visible: page.tabular
                                anchors.bottom: parent.bottom
                                width: parent.width
                                height: 1
                                color: metrics.border
                            }
                        }
                        contentItem: GridLayout {
                            columns: page.tabular ? 6 : 2
                            columnSpacing: page.tabular ? page.cellGap : metrics.gap
                            rowSpacing: metrics.gap
                            ColumnLayout {
                                Layout.row: 0
                                Layout.column: 0
                                Layout.columnSpan: page.tabular ? 1 : 2
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 2
                                Label {
                                    Layout.fillWidth: true
                                    text: row.modelData.label + (page.tabular ? "" : " · " + row.modelData.unit)
                                    color: metrics.text
                                    font.pixelSize: metrics.bodySize
                                    font.weight: Font.Medium
                                    wrapMode: Text.Wrap
                                }

                            }
                            Label {
                                visible: page.tabular
                                Layout.row: 0
                                Layout.column: 1
                                Layout.preferredWidth: page.unitWidth
                                Layout.minimumWidth: page.unitWidth
                                Layout.maximumWidth: page.unitWidth
                                text: row.modelData.unit
                                color: metrics.secondaryText
                                horizontalAlignment: Text.AlignHCenter
                            }
                            HeaderCell {
                                visible: !page.tabular
                                Layout.row: 1
                                Layout.column: 0
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignLeft
                                text: "下限"
                            }
                            HeaderCell {
                                visible: !page.tabular
                                Layout.row: 1
                                Layout.column: 1
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignLeft
                                text: "上限"
                            }
                            IndustrialTextField {
                                id: lower
                                readOnly: page.readOnly
                                focusPolicy: page.readOnly ? Qt.NoFocus : Qt.StrongFocus
                                horizontalAlignment: page.tabular ? TextInput.AlignHCenter : TextInput.AlignRight
                                touchMode: page.touchMode
                                Layout.row: page.tabular ? 0 : 2
                                Layout.column: page.tabular ? 2 : 0
                                Layout.preferredWidth: page.tabular ? page.limitWidth : -1
                                Layout.maximumWidth: page.tabular ? page.limitWidth : Infinity
                                Layout.fillWidth: !page.tabular
                                Layout.minimumWidth: page.tabular ? page.limitWidth : 0
                                Layout.preferredHeight: page.tabular ? page.rowHeight : metrics.controlHeight
                                text: row.modelData.minimum
                                placeholderText: "—"
                                Accessible.name: row.modelData.label + "下限"
                                inputMethodHints: Qt.ImhFormattedNumbersOnly
                                onTextEdited: row.publish()
                            }
                            IndustrialTextField {
                                id: upper
                                readOnly: page.readOnly
                                focusPolicy: page.readOnly ? Qt.NoFocus : Qt.StrongFocus
                                horizontalAlignment: page.tabular ? TextInput.AlignHCenter : TextInput.AlignRight
                                touchMode: page.touchMode
                                Layout.row: page.tabular ? 0 : 2
                                Layout.column: page.tabular ? 3 : 1
                                Layout.preferredWidth: page.tabular ? page.limitWidth : -1
                                Layout.maximumWidth: page.tabular ? page.limitWidth : Infinity
                                Layout.fillWidth: !page.tabular
                                Layout.minimumWidth: page.tabular ? page.limitWidth : 0
                                Layout.preferredHeight: page.tabular ? page.rowHeight : metrics.controlHeight
                                text: row.modelData.maximum
                                placeholderText: "—"
                                Accessible.name: row.modelData.label + "上限"
                                inputMethodHints: Qt.ImhFormattedNumbersOnly
                                onTextEdited: row.publish()
                            }
                            IndustrialCheckBox {
                                id: active
                                enabled: !page.readOnly
                                touchMode: page.touchMode
                                Layout.row: page.tabular ? 0 : 3
                                Layout.column: page.tabular ? 4 : 0
                                Layout.preferredWidth: page.tabular ? page.toggleWidth : -1
                                Layout.minimumWidth: page.tabular ? page.toggleWidth : 0
                                Layout.maximumWidth: page.tabular ? page.toggleWidth : Infinity
                                Layout.preferredHeight: page.tabular ? page.rowHeight : implicitHeight
                                leftPadding: page.tabular ? (page.toggleWidth - implicitIndicatorWidth) / 2 : 6
                                text: page.tabular ? "" : "启用"
                                Accessible.name: row.modelData.label + "启用"
                                checked: row.modelData.enabledMetric
                                onToggled: {
                                    if (!checked) mandatory.checked = false
                                    row.publish()
                                }
                            }
                            IndustrialCheckBox {
                                id: mandatory
                                touchMode: page.touchMode
                                Layout.row: page.tabular ? 0 : 3
                                Layout.column: page.tabular ? 5 : 1
                                Layout.preferredWidth: page.tabular ? page.toggleWidth : -1
                                Layout.minimumWidth: page.tabular ? page.toggleWidth : 0
                                Layout.maximumWidth: page.tabular ? page.toggleWidth : Infinity
                                Layout.preferredHeight: page.tabular ? page.rowHeight : implicitHeight
                                leftPadding: page.tabular ? (page.toggleWidth - implicitIndicatorWidth) / 2 : 6
                                text: page.tabular ? "" : "必测"
                                Accessible.name: row.modelData.label + "必测"
                                enabled: !page.readOnly && active.checked
                                checked: row.modelData.requiredMetric
                                onToggled: row.publish()
                            }

                        }
                    }
                }
            }
        }
    }
}
