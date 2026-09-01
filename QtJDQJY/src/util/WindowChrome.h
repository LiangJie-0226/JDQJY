#ifndef WINDOWCHROME_H
#define WINDOWCHROME_H

/**
 * @file WindowChrome.h
 * @brief 窗口装饰（标题栏外观）跨平台工具头文件。
 */

class QWidget;

/**
 * @brief 窗口装饰（标题栏外观）相关跨平台工具函数。
 *
 * Windows：调用 DWM API 让原生标题栏跟随应用深浅主题；
 * 其他平台：空实现（不报错）。
 */
namespace WindowChrome {

/**
 * @brief 让窗口的系统标题栏使用深色（Windows 10 1809+ / Windows 11）。
 * @param w 顶层窗口（必须已经 ensure 了 native window 句柄）。
 *
 * 注意：必须在窗口创建（show 或 winId() 之后）调用才生效。
 */
void applyDarkTitleBar(QWidget *w);

/**
 * @brief 让窗口的系统标题栏跟随当前主题。
 * @param w 已创建原生句柄的顶层窗口。
 * @param dark true使用深色标题栏，false使用浅色标题栏。
 */
void applyTitleBar(QWidget *w, bool dark);

/**
 * @brief 为无边框窗口的指定标题区域启用鼠标拖动。
 * @param window 要移动的顶层窗口。
 * @param dragHandle 接收拖动操作的标题区域；其非按钮子控件也可拖动。
 */
void enableWindowDrag(QWidget *window, QWidget *dragHandle);

} // namespace WindowChrome

#endif // WINDOWCHROME_H
