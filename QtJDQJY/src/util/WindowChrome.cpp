/**
 * @file WindowChrome.cpp
 * @brief 窗口装饰跨平台工具实现：Windows 通过 DWM API 启用深色标题栏，其他平台空实现。
 */
#include "WindowChrome.h"

#include <QWidget>

#ifdef Q_OS_WIN
#include <windows.h>
#include <dwmapi.h>
#endif

namespace WindowChrome {

/**
 * @brief 让窗口系统标题栏使用深色：依次尝试 DWM 属性值 20（Win11/10 新 build）与 19（旧 build）。
 */
void applyDarkTitleBar(QWidget *w)
{
    if (!w) return;

#ifdef Q_OS_WIN
    // 必须先 ensure native window 句柄
    const HWND hwnd = reinterpret_cast<HWND>(w->winId());
    if (!hwnd) return;

    BOOL useDark = TRUE;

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
#endif
}

} // namespace WindowChrome
