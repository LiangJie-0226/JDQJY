import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 160 } }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 100 } }
    id: keyboard
    objectName: "touchKeyboard"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(760, parent ? parent.width - 16 : 760)
    height: Math.min(450, parent ? parent.height - 16 : 450)
    modal: true
    focus: true
    padding: 12
    closePolicy: Popup.CloseOnEscape
    property var targetControl: null
    property bool numeric: true
    property bool spin: false
    property bool uppercase: true
    property string draft: ""
    property string error: ""
    function edit(target, numbersOnly, spinBox) {
        targetControl = target
        numeric = numbersOnly
        spin = spinBox
        draft = spin ? String(target.value) : target.text
        error = ""
        open()
    }
    function accept() {
        if (!targetControl) { close(); return }
        if (numeric && (draft.trim().length === 0 || !isFinite(Number(draft)))) {
            error = qsTr("请输入有效数值")
            return
        }
        if (spin) {
            const value = Number(draft)
            if (!Number.isInteger(value) || value < targetControl.from || value > targetControl.to) {
                error = qsTr("请输入 %1 到 %2 之间的整数").arg(targetControl.from).arg(targetControl.to)
                return
            }
            targetControl.value = value
        } else {
            const previous = targetControl.text
            targetControl.text = draft
            if (!targetControl.acceptableInput) {
                targetControl.text = previous
                error = qsTr("输入超出允许范围或格式不正确")
                return
            }
            targetControl.editingFinished()
        }
        close()
    }
    ScrollView {
        anchors.fill: parent
        contentWidth: availableWidth
        ColumnLayout {
            width: parent.width
            spacing: 6
            Label { text: keyboard.error.length ? keyboard.error : qsTr("触屏输入"); color: keyboard.error.length ? "#c62828" : palette.text; Layout.fillWidth: true; wrapMode: Text.WordWrap }
            Label { text: keyboard.draft.length ? keyboard.draft : "—"; font.pixelSize: 22; Layout.fillWidth: true; elide: Text.ElideLeft }
            Repeater {
                model: keyboard.numeric ? ["789", "456", "123", "0.-"] : ["1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM_.-"]
                delegate: RowLayout {
                    required property string modelData
                    Layout.fillWidth: true
                    spacing: 6
                    Repeater {
                        model: modelData.split("")
                        delegate: TouchButton { Layout.minimumHeight: 56;
                            required property string modelData
                            Layout.fillWidth: true
                            Layout.minimumWidth: 56
                            text: keyboard.uppercase ? modelData : modelData.toLowerCase()
                            onClicked: { keyboard.draft += text; keyboard.error = "" }
                        }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                TouchButton { Layout.minimumHeight: 56; visible: !keyboard.numeric; text: qsTr("大小写"); onClicked: keyboard.uppercase = !keyboard.uppercase }
                TouchButton { Layout.minimumHeight: 56; text: qsTr("清空"); onClicked: keyboard.draft = "" }
                TouchButton { Layout.minimumHeight: 56; text: qsTr("退格"); onClicked: keyboard.draft = keyboard.draft.slice(0, -1) }
                Item { Layout.fillWidth: true }
                TouchButton { Layout.minimumHeight: 56; text: qsTr("取消"); onClicked: keyboard.close() }
                TouchButton { Layout.minimumHeight: 56; text: qsTr("确定"); highlighted: true; onClicked: keyboard.accept() }
            }
        }
    }
}
