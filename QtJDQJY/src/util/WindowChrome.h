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
 * Windows：调用 DWM API 启用 Mica/深色标题栏；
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

} // namespace WindowChrome

#endif // WINDOWCHROME_H
