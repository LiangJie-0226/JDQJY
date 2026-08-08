#ifndef GLASSPANEL_H
#define GLASSPANEL_H

#include <QFrame>
#include <QLabel>
#include <QVBoxLayout>

/**
 * @file GlassPanel.h
 * @brief 通用「玻璃面板」容器，提供圆角、半透明背景与标题/副标题。
 *
 * QSS 通过 objectName="GlassPanel" 控制外观；调用方通过 body() 拿到内容区，
 * 在其上自行布局。组件名/标题位置由本控件固化，外部不可干预，确保 v4 视觉一致。
 */
class GlassPanel : public QFrame
{
    Q_OBJECT
public:
    /**
     * @brief 构造函数
     * @param title    面板主标题，显示在左上角
     * @param subtitle 面板副标题，显示在右上角（可为空）
     * @param parent   父窗口指针
     */
    explicit GlassPanel(const QString &title, const QString &subtitle = QString(), QWidget *parent = nullptr);

    /** @brief 获取内容区 QWidget 指针，用于在外部添加自定义布局。 */
    QWidget *body() const { return m_body; }

    /** @brief 动态修改副标题文本。
     *  @param s 新的副标题字符串 */
    void setSubtitle(const QString &s) { m_sub->setText(s); }

    /** @brief 动态修改主标题文本。
     *  @param t 新的主标题字符串 */
    void setTitle(const QString &t) { m_title->setText(t); }

private:
    QLabel *m_title = nullptr; /**< 左上角主标题标签 */
    QLabel *m_sub   = nullptr; /**< 右上角副标题标签 */
    QWidget *m_body = nullptr; /**< 内容区域，供外部填充控件 */
};

#endif // GLASSPANEL_H
