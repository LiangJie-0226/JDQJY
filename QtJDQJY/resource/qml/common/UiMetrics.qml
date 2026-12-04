// 作者 Liangjie，2026-11-26。各 QML 页面共享逻辑尺寸和基础配色。
import QtQuick

QtObject {
    property bool touch: false
    readonly property int controlHeight: touch ? 56 : 36
    readonly property int controlIconSize: touch ? 24 : 20
    readonly property int controlRadius: 6
    readonly property int controlPadding: touch ? 14 : 10
    readonly property int controlSpacing: touch ? 8 : 6
    readonly property int navigationHeight: touch ? 56 : 40
    readonly property int tableRowHeight: touch ? 64 : 40
    readonly property int bodySize: touch ? 16 : 13
    readonly property int titleSize: touch ? 18 : 15
    readonly property int captionSize: touch ? 14 : 12
    readonly property int gap: touch ? 12 : 8
    // 使用 Qt 逻辑尺寸，Windows DPI 缩放和 Linux 工作区共用同一判断。
    function compactViewport(viewWidth, viewHeight) {
        return viewWidth < bodySize * 80 || viewHeight < controlHeight * 10 + gap * 12
    }
    function canSplit(viewWidth, viewHeight) {
        // 列表与表单都保留可读宽度，不能只依据屏幕物理分辨率分栏。
        return viewWidth >= bodySize * 80 + gap * 3
            && viewHeight >= controlHeight * 6 + gap * 5
    }
    property SystemPalette colors: SystemPalette { colorGroup: SystemPalette.Active }
    readonly property bool dark: colors.window.r < 0.5
    readonly property color canvas: dark ? "#091429" : colors.window
    readonly property color surface: colors.window
    readonly property color card: dark ? colors.alternateBase : "#ffffff"
    readonly property color text: colors.windowText
    readonly property color secondaryText: colors.placeholderText
    readonly property color border: colors.mid
    readonly property color accent: colors.highlight
    readonly property color canvasBottom: dark ? "#0c1932" : canvas
    readonly property color field: colors.base
    readonly property color selection: dark ? "#293a5e" : "#e0effd"
    readonly property color selectionBorder: dark ? "#91e9f3" : accent
    readonly property color error: dark ? "#ff8793" : "#b42342"
    readonly property color success: dark ? "#64e6a1" : "#167548"
}
