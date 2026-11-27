#ifndef WINDOWCHROME_H
#define WINDOWCHROME_H

/**
 * @file WindowChrome.h
 * @brief 窗口装饰（标题栏外观）跨平台工具头文件。
 */

class QWindow;

/**
 * @brief 窗口装饰（标题栏外观）相关跨平台工具函数。
 *
 * Windows：调用 DWM API 让原生标题栏跟随应用深浅主题；
 * 其他平台：空实现（不报错）。
 */
namespace WindowChrome {

/**
 * @brief 为 Qt Quick 窗口应用系统标题栏主题。
 * @param window 顶层窗口。
 * @param dark true 使用深色，false 使用浅色。
 */
void applyTitleBar(QWindow *window, bool dark);

} // namespace WindowChrome

#endif // WINDOWCHROME_H
