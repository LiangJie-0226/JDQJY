/**
 * @file ElidedLabel.cpp
 * @brief ElidedLabel 实现：按可用宽度右截断绘制文本。
 */
#include "ElidedLabel.h"

#include <QPainter>
#include <QPaintEvent>

ElidedLabel::ElidedLabel(QWidget *parent)
    : QLabel(parent)
{
}

ElidedLabel::ElidedLabel(const QString &text, QWidget *parent)
    : QLabel(text, parent)
{
}

QSize ElidedLabel::minimumSizeHint() const
{
    /* 卡片内长文本（型号全名、指标清单等）只允许被截断，不允许反向
     * 撑大工位卡片的最小宽度；高度保持与普通标签一致。 */
    return QSize(0, QLabel::minimumSizeHint().height());
}

QSize ElidedLabel::sizeHint() const
{
    QSize hint = QLabel::sizeHint();
    hint.setWidth(qMin(hint.width(), 160));
    return hint;
}

void ElidedLabel::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)
    QPainter painter(this);
    const QString elided = fontMetrics().elidedText(
        text(), Qt::ElideRight, contentsRect().width());
    painter.drawText(contentsRect(), alignment(), elided);
}
