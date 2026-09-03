/**
 * @file ElidedLabel.h
 * @brief 文本超宽时以省略号截断显示的标签控件。
 */
#ifndef ELIDEDLABEL_H
#define ELIDEDLABEL_H

#include <QLabel>

/**
 * @class ElidedLabel @brief 长文本不撑宽父布局的单行标签。
 *
 * 宽度方向不参与父布局的最小尺寸计算（minimumSizeHint 宽度为0），
 * 文本超出当前可用宽度时以“…”右截断绘制；完整文本保留在 text()
 * 中，需要展示全文时由调用方自行设置 toolTip。
 */
class ElidedLabel final : public QLabel
{
    Q_OBJECT
public:
    explicit ElidedLabel(QWidget *parent = nullptr);
    explicit ElidedLabel(const QString &text, QWidget *parent = nullptr);

    /** @brief 宽度返回0避免撑大父级最小宽度；高度沿用QLabel。 */
    QSize minimumSizeHint() const override;
    QSize sizeHint() const override;

protected:
    /** @brief 以省略号截断后的文本替代QLabel默认绘制。 */
    void paintEvent(QPaintEvent *event) override;
};

#endif // ELIDEDLABEL_H
