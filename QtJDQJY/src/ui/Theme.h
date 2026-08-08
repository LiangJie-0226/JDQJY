#ifndef THEME_H
#define THEME_H

#include <QColor>

/**
 * @file Theme.h
 * @brief Tech Dark v4 主题色板的 C++ 常量。
 *
 * 用于自绘控件（VoltageChartWidget、RelayDiagramWidget、SparkWidget 等）
 * 直接取色。与 resource/qss/dark_industrial.qss 中 QSS 取色保持一致，
 * 修改 QSS 配色时请同步修改本文件，避免 QSS 与画布颜色不一致。
 */
namespace Theme {

// 背景层级
inline const QColor Bg          ("#08111f");          ///< 最深背景色
inline const QColor Bg2         ("#0d1728");          ///< 次级背景色
inline const QColor Panel       (13, 24, 44, 220);    ///< 面板底色（带透明度）
inline const QColor PanelStrong (15, 29, 54, 240);    ///< 强调面板底色
inline const QColor PanelSoft   (17, 34, 61, 200);    ///< 柔和面板底色

// 边框与分隔线
inline const QColor Line        (84, 143, 255, 46);   ///< 细边框/分隔线
inline const QColor LineStrong  (84, 143, 255, 92);   ///< 强调边框

// 文字颜色
inline const QColor Text        ("#ebf3ff");          ///< 主文字色（高亮白）
inline const QColor TextDim     ("#8ea6c7");          ///< 次要文字色（灰蓝）

// 功能语义色
inline const QColor Cyan        ("#55d8ff");          ///< 青色（信息、强调）
inline const QColor Blue        ("#5b7cff");          ///< 蓝色（主品牌）
inline const QColor Lime        ("#67f7b1");          ///< 青柠色（通过/正常）
inline const QColor Amber       ("#ffcf5a");          ///< 琥珀色（警告）
inline const QColor Red         ("#ff5378");          ///< 红色（错误/失败）
inline const QColor Coil        ("#ff8e3c");          ///< 线圈橙（专用语义）
inline const QColor Purple      ("#aa7bff");          ///< 紫色（品牌渐变尾色）

// 继电器专用色
inline const QColor NcRed       ("#ff6d8e");          ///< 常闭端红色
inline const QColor NoLime      ("#b2ffd9");          ///< 常开端青柠色
inline const QColor MetalGray   ("#90a7c3");          ///< 金属触点灰

} // namespace Theme

#endif // THEME_H
