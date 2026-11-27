/**
 * @file WindowChrome.cpp
 * @brief 窗口装饰跨平台工具实现：Windows 通过 DWM API 启用深色标题栏，其他平台空实现。
 */
#include "WindowChrome.h"
#include <QWindow>

#ifdef Q_OS_WIN
#include <windows.h>
#include <dwmapi.h>
#endif

namespace WindowChrome {

void applyTitleBar(QWindow *w, bool dark)
{
    if (!w) return;

#ifdef Q_OS_WIN
    // 必须先 ensure native window 句柄
    const HWND hwnd = reinterpret_cast<HWND>(w->winId());
    if (!hwnd) return;

    const BOOL useDark = dark ? TRUE : FALSE;

    // Windows 11 / 10 build 19041+ 使用值 20，此前 build 18985~19041 使用值 19。
    // 两个值都尝试一遍：失败的会被忽略。
    constexpr DWORD DWMWA_USE_IMMERSIVE_DARK_MODE      = 20;
    constexpr DWORD DWMWA_USE_IMMERSIVE_DARK_MODE_OLD  = 19;

    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE,
                          &useDark, sizeof(useDark));
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE_OLD,
                          &useDark, sizeof(useDark));
#else
    Q_UNUSED(w);
    Q_UNUSED(dark);
#endif
}

} // namespace WindowChrome
