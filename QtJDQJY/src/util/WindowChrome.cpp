/**
 * @file WindowChrome.cpp
 * @brief 窗口装饰跨平台工具实现：Windows 通过 DWM API 启用深色标题栏，其他平台空实现。
 */
#include "WindowChrome.h"

#include <QAbstractButton>
#include <QEvent>
#include <QMouseEvent>
#include <QObject>
#include <QPointer>
#include <QWidget>

#ifdef Q_OS_WIN
#include <windows.h>
#include <dwmapi.h>
#endif

namespace WindowChrome {

namespace {

/** @brief 将标题区的鼠标操作转换为顶层窗口移动。 */
class WindowDragFilter final : public QObject
{
public:
    explicit WindowDragFilter(QWidget *window)
        : QObject(window), m_window(window)
    {
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        Q_UNUSED(watched);
        if (m_window == nullptr)
            return QObject::eventFilter(watched, event);

        if (event->type() == QEvent::MouseButtonPress) {
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (mouse->button() != Qt::LeftButton)
                return QObject::eventFilter(watched, event);
            m_dragOffset = mouse->globalPosition().toPoint()
                           - m_window->frameGeometry().topLeft();
            m_dragging = true;
            return true;
        } else if (event->type() == QEvent::MouseMove && m_dragging) {
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (mouse->buttons().testFlag(Qt::LeftButton)) {
                m_window->move(mouse->globalPosition().toPoint() - m_dragOffset);
                return true;
            }
        } else if (event->type() == QEvent::MouseButtonRelease) {
            m_dragging = false;
            return true;
        }
        return QObject::eventFilter(watched, event);
    }

private:
    QPointer<QWidget> m_window;
    QPoint m_dragOffset;
    bool m_dragging = false;
};

} // namespace

/**
 * @brief 让窗口系统标题栏使用深色：依次尝试 DWM 属性值 20（Win11/10 新 build）与 19（旧 build）。
 */
void applyDarkTitleBar(QWidget *w)
{
    applyTitleBar(w, true);
}

void applyTitleBar(QWidget *w, bool dark)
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

void enableWindowDrag(QWidget *window, QWidget *dragHandle)
{
    if (window == nullptr || dragHandle == nullptr)
        return;

    auto *filter = new WindowDragFilter(window);
    dragHandle->installEventFilter(filter);
    const QList<QWidget *> children = dragHandle->findChildren<QWidget *>();
    for (QWidget *child : children) {
        if (qobject_cast<QAbstractButton *>(child) == nullptr)
            child->installEventFilter(filter);
    }
}

} // namespace WindowChrome
