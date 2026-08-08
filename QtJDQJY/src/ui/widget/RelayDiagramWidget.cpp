/**
 * @file RelayDiagramWidget.cpp
 * @brief 继电器结构自绘示意图控件实现。
 *
 * Author : LiangJie
 * Created: 2026-05-07
 */
#include "RelayDiagramWidget.h"
#include "ui/Theme.h"
#include <QPainter>
#include <QPainterPath>
#include <QLinearGradient>
#include <QFont>
#include <QtMath>

/**
 * @brief 构造函数：启动呼吸动画定时器。
 * @param parent 父窗口指针
 *
 * 设置最小尺寸 520×280，禁用样式背景以支持完全自绘。
 * m_anim 每 40ms 触发一次，更新 m_phase 相位并重绘。
 */
RelayDiagramWidget::RelayDiagramWidget(QWidget *parent)
    : QWidget(parent)
{
    // 逻辑画布 760×360，按 ~2.1 宽高比展示。最小 460×220 保证小窗下可读，
    // 最大限高 360 防止纵向拉得过高出现大块空白。
    setMinimumSize(460, 220);
    setMaximumHeight(360);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    setAttribute(Qt::WA_StyledBackground, false);
    connect(&m_anim, &QTimer::timeout, this, [this](){
        m_phase += 0.06;
        if (m_phase > 6.283) m_phase -= 6.283;
        update();
    });
    m_anim.start(40);
}

/**
 * @brief 设置并限制触点对数量。
 * @param n 目标对数，会被钳制在 [1, 4] 区间
 */
void RelayDiagramWidget::setPairCount(int n)
{
    m_pairs = qBound(1, n, 4);
    update();
}

/**
 * @brief 切换线圈通电状态。
 * @param on true 为吸合，false 为释放
 */
void RelayDiagramWidget::setEnergized(bool on)
{
    m_energized = on;
    update();
}

/**
 * @brief 自绘事件：绘制 4PDT 继电器物理结构示意图。
 *
 * 绘制流程（分节见函数内 // ===== 标记）：
 * ① 外壳/底座  ② 左侧线圈块（橙色 + 绕组 zigzag）  ③ 中部铁芯/磁轭/衔铁
 * ④ 右侧 N 对触点（NC红/COM青/NO绿，呼吸 halo）  ⑤ 底部端子排
 *
 * 内部以 760×360 逻辑画布作图，再按宽高比等比缩放到当前组件尺寸。
 */
void RelayDiagramWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    // 逻辑画布 760×360；按比例缩放到组件尺寸，保持长宽比。
    qreal sx = width()  / 760.0;
    qreal sy = height() / 360.0;
    qreal s = qMin(sx, sy);
    p.translate((width() - 760 * s) / 2.0, (height() - 360 * s) / 2.0);
    p.scale(s, s);

    // ===== ① 外壳 / 底座 =====
    // 透明外壳：纵向淡蓝渐变 + 圆角描边
    QLinearGradient cover(0, 18, 0, 350);
    cover.setColorAt(0, QColor(180, 220, 255, 30));
    cover.setColorAt(1, QColor(180, 220, 255, 6));
    p.setPen(QPen(QColor(165, 210, 255, 50), 1.4));
    p.setBrush(cover);
    p.drawRoundedRect(QRectF(22, 18, 716, 332), 24, 24);

    // 底部端子排底座：深色渐变圆角矩形
    QLinearGradient base(0, 290, 0, 338);
    base.setColorAt(0, QColor("#182842"));
    base.setColorAt(1, QColor("#0E1726"));
    p.setPen(QPen(QColor(84, 143, 255, 40), 1));
    p.setBrush(base);
    p.drawRoundedRect(QRectF(38, 290, 684, 48), 10, 10);

    // ===== ② 左侧线圈块（橙色） =====
    p.setPen(QPen(QColor(255, 142, 60, 115), 2));
    p.setBrush(QColor(255, 142, 60, 20));
    p.drawRoundedRect(QRectF(78, 116, 120, 96), 18, 18);

    p.setPen(QPen(QColor(255, 142, 60, 90), 1.4));
    p.setBrush(QColor(255, 142, 60, 26));
    p.drawRoundedRect(QRectF(102, 106, 72, 116), 12, 12);

    // 线圈绕组 zigzag：6 段三次贝塞尔曲线串联
    QPainterPath wind;
    wind.moveTo(106, 146);
    for (int i = 0; i < 6; ++i) {
        qreal x = 106 + i * 14;
        wind.cubicTo(x + 4, 124, x + 10, 124, x + 14, 146);
    }
    p.setPen(QPen(QColor("#FFB87A"), 7, Qt::SolidLine, Qt::RoundCap));
    p.drawPath(wind);

    // 铁芯（竖直金属条，金属渐变）
    QLinearGradient metal(0, 0, 1, 1);
    metal.setColorAt(0, Theme::MetalGray);
    metal.setColorAt(0.5, QColor("#5D7594"));
    metal.setColorAt(1, QColor("#8CA3C0"));
    p.setPen(Qt::NoPen);
    p.setBrush(metal);
    p.drawRoundedRect(QRectF(136, 86, 12, 156), 6, 6);

    // 线圈抽头引线（A1/A2 方向）
    p.setPen(QPen(Theme::Coil, 3));
    p.drawLine(QPointF(66, 164), QPointF(102, 164));
    p.drawLine(QPointF(174, 164), QPointF(250, 164));

    // 线圈区文字标签（等宽字体）
    p.setPen(QColor("#FFC89B"));
    QFont f = p.font();
    f.setFamily("JetBrains Mono");
    f.setPointSizeF(8.5);
    p.setFont(f);
    p.drawText(QPointF(88, 96), "线圈绕组");
    p.drawText(QPointF(116, 260), "A1 / A2");

    // ===== ③ 磁轭 / 衔铁 =====
    p.setPen(Qt::NoPen);
    p.setBrush(metal);
    p.drawRoundedRect(QRectF(246, 152, 166, 24), 10, 10);  // yoke
    p.drawRoundedRect(QRectF(396, 84, 18, 140), 8, 8);     // vertical post

    // 衔铁连杆：通电时绕支点倾斜 4° 以表现吸合
    qreal tilt = m_energized ? 4.0 : 0.0;
    p.save();
    p.translate(412, 92);
    p.rotate(tilt);
    QPainterPath lever;
    lever.moveTo(-2, 0);
    lever.cubicTo(40, 0, 90, 4, 130, 0);
    p.setPen(QPen(metal, 11, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPath(lever);
    p.restore();

    // Spring at the right of armature
    p.setPen(QPen(QColor("#AFC3DA"), 4));
    QPainterPath spring;
    spring.moveTo(548, 96);
    spring.cubicTo(556, 110, 558, 126, 552, 142);
    p.drawPath(spring);

    p.setPen(QColor("#B9CBE0"));
    f.setPointSizeF(8.5);
    p.setFont(f);
    p.drawText(QPointF(280, 144), "铁芯 / 磁轭");
    p.drawText(QPointF(466, 64), "衔铁 + 回位弹片");

    // ===== ④ 右侧触点对（NC红 / COM青 / NO绿，呼吸 halo） =====
    for (int i = 0; i < m_pairs; ++i) {
        qreal cy = 88 + i * 50;

        // 呼吸 halo：按动画相位正弦脉动，各对相位错开
        qreal pulse = 0.5 + 0.4 * qSin(m_phase + i * 0.6);
        QColor halo = Theme::Lime;
        halo.setAlphaF(0.18 * pulse);
        p.setPen(QPen(QColor(103, 247, 177, 80), 1));
        p.setBrush(halo);
        p.drawRoundedRect(QRectF(540, cy, 118, 38), 12, 12);

        // 三根接线柱：NC（红）、COM（青）、NO（青柠）
        p.setPen(QPen(Theme::NcRed, 4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(566, cy + 10), QPointF(566, cy + 30));
        p.setPen(QPen(Theme::Cyan, 4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(600, cy + 10), QPointF(600, cy + 30));
        p.setPen(QPen(Theme::NoLime, 4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(634, cy + 10), QPointF(634, cy + 30));

        // 动触点连杆：断电时 COM→NC，通电时 COM→NO
        qreal toX = m_energized ? 634 : 566;
        p.setPen(QPen(QColor("#C7D6E8"), 4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(600, cy + 30), QPointF(toX, cy + 18));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#C7D6E8"));
        p.drawEllipse(QPointF(600, cy + 30), 5, 5);

        // 触点对编号标签（NCn / COMn / NOn）
        f.setPointSizeF(7.5);
        p.setFont(f);
        p.setPen(Theme::NcRed);
        p.drawText(QPointF(549, cy - 2), QString("NC%1").arg(i + 1));
        p.setPen(Theme::Cyan);
        p.drawText(QPointF(589, cy - 2), QString("COM%1").arg(i + 1));
        p.setPen(Theme::NoLime);
        p.drawText(QPointF(625, cy - 2), QString("NO%1").arg(i + 1));

        // 磁轭 → 触点对的虚线联动线
        p.setPen(QPen(QColor(85, 216, 255, 56), 1.5, Qt::DashLine));
        p.drawLine(QPointF(414, 102 + i * 28), QPointF(566, cy + 10));
    }

    // ===== ⑤ 底部端子排引脚编号 =====
    p.setPen(QColor("#B4C7DD"));
    f.setPointSizeF(8.0);
    p.setFont(f);
    for (int i = 0; i < 4; ++i) {
        p.drawText(QPointF(540, 354 - 16 * (3 - i)),
                   QString::asprintf("%d1  %d2  %d4", i + 1, i + 1, i + 1));
    }
    p.drawText(QPointF(500, 322), "底部端子排 / 引脚编号");

    // A1 / A2 线圈端子标签块
    p.setPen(QPen(QColor(255, 142, 60, 70), 1));
    p.setBrush(QColor(255, 142, 60, 26));
    p.drawRoundedRect(QRectF(56, 332, 58, 30), 8, 8);
    p.drawRoundedRect(QRectF(124, 332, 58, 30), 8, 8);
    p.setPen(QColor("#FFC89B"));
    p.drawText(QPointF(74, 351), "A1");
    p.drawText(QPointF(142, 351), "A2");
}
