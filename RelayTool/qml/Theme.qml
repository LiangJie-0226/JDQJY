import QtQuick

/** 设计令牌（每页实例化一份，readonly 无状态）：色板/字号/间距/圆角集中定义。
 *  深色主题跟随 ctrl.themeDark（QSettings 持久化）；波形区恒为深色示波器风格不参与切换。 */
QtObject {
    id: t
    property bool dark: ctrl.themeDark          // 全局主题开关（DeviceController 持久化）

    // 色板（浅色 / 深色）
    readonly property color windowBg: dark ? "#141b26" : "#eef3f8"     // 窗口底
    readonly property color cardBg:   dark ? "#1c2634" : "#ffffff"     // 卡片
    readonly property color cardAlt:  dark ? "#222e3e" : "#f5f8fc"     // 卡片次级/分组底
    readonly property color zebra:    dark ? "#23272d" : "#fafbfc"     // 表格斑马纹
    readonly property color tableHead: dark ? "#2b3037" : "#f0f2f4"    // 表头底
    readonly property color border:      dark ? "#415169" : "#d4dfec"
    readonly property color borderLight: dark ? "#30353c" : "#e6e9ec"
    readonly property color primary:     dark ? "#60a5fa" : "#2563eb"  // 主色（选中/强调）
    readonly property color primaryDark: dark ? "#4a8ae0" : "#1258a0"
    readonly property color running:  "#43a047"                         // 运行/成功（两主题通用）
    readonly property color runningBg: dark ? "#1b3320" : "#e8f5e9"     // 运行徽标底
    readonly property color warning:   dark ? "#ffa726" : "#ef6c00"
    readonly property color warningBg: dark ? "#3a2a14" : "#fff3e0"
    readonly property color errorBg: dark ? "#39252b" : "#fff0ef"
    readonly property color error:     dark ? "#ef5350" : "#c62828"
    readonly property color textMain:  dark ? "#e8eaed" : "#2f3336"
    readonly property color textSub:   dark ? "#a8adb3" : "#606466"
    readonly property color textWeak:  dark ? "#9aaac0" : "#68788e"
    readonly property color inputBg:    dark ? "#172130" : "#ffffff"    // 输入框底

    readonly property bool touch: ctrl.touchUi
    readonly property int controlHeight: touch ? 56 : 32
    readonly property int controlWidth: touch ? 56 : 32
    readonly property int spinButtonWidth: touch ? 56 : 28
    readonly property int navigationHeight: touch ? 64 : 44
    readonly property int toolbarHeight: touch ? 72 : 44
    readonly property int iconSize: touch ? 26 : 20
    readonly property int rowHeight: touch ? 64 : 38

    readonly property int motionFast: 100
    readonly property int motionNormal: 180

    // 字号
    readonly property int fontTitle: touch ? 18 : 15
    readonly property int fontBody: touch ? 16 : 13
    readonly property int fontCaption: touch ? 14 : 12

    // 间距
    readonly property int spaceXS: 4
    readonly property int spaceS: 8
    readonly property int spaceM: 12
    readonly property int spaceL: 16

    // 形状
    readonly property int radius: 6

    // 通道类型徽标色
    readonly property color voltageColor: primary
    readonly property color currentColor: warning
}
