/**
 * @file GlassPanel.cpp
 * @brief 玻璃拟态面板容器控件实现。
 *
 * Author : LiangJie
 * Created: 2026-05-07
 */
#include "GlassPanel.h"
#include <QHBoxLayout>
#include <QFrame>

/**
 * @brief 构造函数：构建玻璃面板的标准布局。
 * @param title    面板主标题
 * @param subtitle 面板副标题（可选）
 * @param parent   父窗口指针
 *
 * 布局从上到下依次为：
 * 1. 水平标题栏（主标题 + 弹簧 + 副标题）；
 * 2. 1px 半透明水平分隔线；
 * 3. 可拉伸的内容区 m_body。
 * 四周保留 16/14 边距，确保与 QSS 中 "GlassPanel" 的圆角不重叠。
 */
GlassPanel::GlassPanel(const QString &title, const QString &subtitle, QWidget *parent)
    : QFrame(parent)
{
    setObjectName("GlassPanel");
    setFrameShape(QFrame::NoFrame);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    auto *header = new QHBoxLayout();
    header->setSpacing(8);
    m_title = new QLabel(title, this);
    m_title->setObjectName("PanelTitle");
    m_sub = new QLabel(subtitle, this);
    m_sub->setObjectName("PanelSub");
    m_sub->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    header->addWidget(m_title);
    header->addStretch();
    header->addWidget(m_sub);
    root->addLayout(header);

    auto *sep = new QFrame(this);
    sep->setFrameShape(QFrame::HLine);
    sep->setStyleSheet("background-color: rgba(84,143,255,46); max-height:1px;");
    sep->setFixedHeight(1);
    root->addWidget(sep);

    m_body = new QWidget(this);
    m_body->setAttribute(Qt::WA_StyledBackground, false);
    root->addWidget(m_body, 1);
}
