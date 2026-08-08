/**
 * @file VoltageChartWidget.cpp
 * @brief 电压曲线自绘图表控件实现。
 *
 * Author : LiangJie
 * Created: 2026-05-07
 */
#include "VoltageChartWidget.h"
#include "ui/Theme.h"
#include <QPainter>
#include <QPainterPath>
#include <QFont>
#include <QFontMetrics>

/**
 * @brief 构造函数：设置最小高度并禁用样式背景以支持自绘。
 * @param parent 父窗口指针
 */
VoltageChartWidget::VoltageChartWidget(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(180);
    setAttribute(Qt::WA_StyledBackground, false);
}

/**
 * @brief 设置 Y 轴范围并触发重绘。
 * @param minV 下限电压
 * @param maxV 上限电压
 */
void VoltageChartWidget::setRange(double minV, double maxV)
{
    m_minV = minV;
    m_maxV = maxV;
    update();
}

/**
 * @brief 设置 X 轴最大步数并触发重绘。
 * @param maxSteps 最大扫描步数
 */
void VoltageChartWidget::setMaxSteps(int maxSteps)
{
    m_maxSteps = qMax(1, maxSteps);
    update();
}

/**
 * @brief 追加一个扫描点并触发重绘。
 * @param stepIndex    扫描步序号
 * @param setVoltage   设定输出电压
 * @param readVoltage  实际读取电压
 * @param contactClosed 触点是否已闭合
 */
void VoltageChartWidget::appendScanPoint(int stepIndex, double setVoltage,
                                         double readVoltage, bool contactClosed)
{
    ScanPoint pt;
    pt.stepIndex = stepIndex;
    pt.setVoltage = setVoltage;
    pt.readVoltage = readVoltage;
    pt.contactClosed = contactClosed;
    m_points.append(pt);
    update();
}

/**
 * @brief 兼容旧接口：追加电压采样点。
 * @param voltage 采样电压值
 *
 * 映射为 stepIndex = 当前点数, setVoltage = readVoltage = voltage, contactClosed = false。
 */
void VoltageChartWidget::appendSample(double voltage)
{
    appendScanPoint(m_points.size(), voltage, voltage, false);
}

/**
 * @brief 设置吸合临界点并触发重绘。
 * @param stepIndex 吸合步序号
 * @param voltage   吸合电压
 */
void VoltageChartWidget::setPickupMarker(int stepIndex, double voltage)
{
    m_hasPickup = true;
    m_pickupStep = stepIndex;
    m_pickupVoltage = voltage;
    update();
}

/**
 * @brief 设置释放临界点并触发重绘。
 * @param stepIndex 释放步序号
 * @param voltage   释放电压
 */
void VoltageChartWidget::setReleaseMarker(int stepIndex, double voltage)
{
    m_hasRelease = true;
    m_releaseStep = stepIndex;
    m_releaseVoltage = voltage;
    update();
}

/**
 * @brief 清空所有扫描点、临界点标记并重绘。
 */
void VoltageChartWidget::reset()
{
    m_points.clear();
    m_hasPickup = false;
    m_pickupStep = -1;
    m_pickupVoltage = 0.0;
    m_hasRelease = false;
    m_releaseStep = -1;
    m_releaseVoltage = 0.0;
    update();
}

/**
 * @brief 获取最新设定电压，若为空则返回 0.0。
 */
double VoltageChartWidget::currentVoltage() const
{
    return m_points.isEmpty() ? 0.0 : m_points.last().setVoltage;
}

/**
 * @brief 自绘事件：绘制圆角底板、网格、坐标轴、散点、折线、临界点及当前步高亮。
 *
 * 绘制层次：
 * 1. 半透明圆角矩形外框；
 * 2. 淡色网格线；
 * 3. 坐标轴及标签（X 轴：扫描步序号，Y 轴：电压）；
 * 4. 按 stepIndex 顺序用细线连接各点；
 * 5. 散点：未闭合为青色小圆，已闭合为绿色小圆；
 * 6. 吸合/释放临界点箭头与文字标注；
 * 7. 当前步虚线竖线高亮。
 */
void VoltageChartWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    QRect r = rect();

    // 1. 底板：半透明圆角矩形外框
    p.setPen(QPen(Theme::Line, 1));
    p.setBrush(QColor(255, 255, 255, 6));
    p.drawRoundedRect(r.adjusted(0, 0, -1, -1), 14, 14);

    // 字体设置
    QFont f = p.font();
    f.setFamily("JetBrains Mono");
    f.setPointSize(10);
    p.setFont(f);
    QFontMetrics fm(f);

    // 计算绘图区域（留出坐标轴标签空间）
    int leftMargin = 50;   // Y 轴标签
    int topMargin = 14;
    int rightMargin = 14;
    int bottomMargin = 28; // X 轴标签
    QRect plot = r.adjusted(leftMargin, topMargin, -rightMargin, -bottomMargin);
    if (plot.width() < 20 || plot.height() < 20)
        return;

    // 计算 X 轴上限
    int maxStepIndex = 0;
    for (const auto &pt : m_points) {
        if (pt.stepIndex > maxStepIndex)
            maxStepIndex = pt.stepIndex;
    }
    int xMax = qMax(m_maxSteps, maxStepIndex);
    if (xMax < 1)
        xMax = 1;

    // 坐标转换函数
    auto xFor = [&](int step) -> double {
        double ratio = double(step) / double(xMax);
        return plot.left() + ratio * plot.width();
    };
    auto yFor = [&](double voltage) -> double {
        double ratio = (voltage - m_minV) / (m_maxV - m_minV);
        ratio = qBound(0.0, ratio, 1.0);
        return plot.bottom() - ratio * plot.height();
    };

    // 2. 网格
    p.setPen(QPen(QColor(255, 255, 255, 14), 1));
    // 竖线（X 轴方向 5 等分）
    for (int i = 0; i <= 5; ++i) {
        double x = plot.left() + (plot.width() / 5.0) * i;
        p.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
    }
    // 横线（Y 轴方向 4 等分）
    for (int i = 0; i <= 4; ++i) {
        double y = plot.top() + (plot.height() / 4.0) * i;
        p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
    }

    // 3. 坐标轴标签
    p.setPen(Theme::TextDim);
    // Y 轴左侧标签
    QString yMaxStr = QString("%1V").arg(m_maxV, 0, 'f', 2);
    QString yMinStr = QString("%1V").arg(m_minV, 0, 'f', 2);
    QString yMidStr = QString("%1V").arg((m_minV + m_maxV) / 2.0, 0, 'f', 2);
    int labelW = fm.horizontalAdvance(yMaxStr) + 4;
    p.drawText(QRectF(plot.left() - labelW - 4, plot.top() - 6, labelW, 16),
               Qt::AlignRight | Qt::AlignVCenter, yMaxStr);
    p.drawText(QRectF(plot.left() - labelW - 4, plot.top() + plot.height() / 2.0 - 8, labelW, 16),
               Qt::AlignRight | Qt::AlignVCenter, yMidStr);
    p.drawText(QRectF(plot.left() - labelW - 4, plot.bottom() - 10, labelW, 16),
               Qt::AlignRight | Qt::AlignVCenter, yMinStr);

    // X 轴底部标签
    for (int i = 0; i <= 4; ++i) {
        int stepVal = qRound((xMax / 4.0) * i);
        QString stepStr = QString::number(stepVal);
        double x = plot.left() + (plot.width() / 4.0) * i;
        int strW = fm.horizontalAdvance(stepStr);
        p.drawText(QRectF(x - strW / 2.0, plot.bottom() + 4, strW, 16),
                   Qt::AlignCenter, stepStr);
    }

    if (m_points.isEmpty())
        return;

    // 4. 折线：按 stepIndex 顺序连接各点（取 setVoltage 作为 Y 值）
    QPainterPath linePath;
    bool first = true;
    for (const auto &pt : m_points) {
        double x = xFor(pt.stepIndex);
        double y = yFor(pt.setVoltage);
        if (first) {
            linePath.moveTo(x, y);
            first = false;
        } else {
            linePath.lineTo(x, y);
        }
    }
    p.setPen(QPen(QColor("#55d8ff"), 1.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPath(linePath);

    // 5. 散点绘制
    for (const auto &pt : m_points) {
        double x = xFor(pt.stepIndex);
        double y = yFor(pt.setVoltage);
        if (pt.contactClosed) {
            // 触点已闭合：绿色小圆点，直径 4px
            p.setPen(Qt::NoPen);
            p.setBrush(QColor("#67f7b1"));
            p.drawEllipse(QPointF(x, y), 2.0, 2.0);
        } else {
            // 触点未闭合：青色小圆点，直径 3px
            p.setPen(Qt::NoPen);
            p.setBrush(QColor("#55d8ff"));
            p.drawEllipse(QPointF(x, y), 1.5, 1.5);
        }
    }

    // 6. 临界点标记
    int arrowHalfW = 6;
    int arrowH = 8;
    int textOffset = 4;
    p.setPen(Theme::Amber);
    p.setBrush(Theme::Amber);

    // 吸合临界点：向上箭头 + V_pickup=X.XXV
    if (m_hasPickup) {
        double px = xFor(m_pickupStep);
        double py = yFor(m_pickupVoltage);
        // 绘制向上三角形
        QPolygonF arrow;
        arrow << QPointF(px, py - arrowH)
              << QPointF(px - arrowHalfW, py)
              << QPointF(px + arrowHalfW, py);
        p.drawPolygon(arrow);
        // 文字标注
        QString label = QString("V_pickup=%1V").arg(m_pickupVoltage, 0, 'f', 2);
        int tw = fm.horizontalAdvance(label);
        QRectF textRect(px - tw / 2.0, py - arrowH - textOffset - 14, tw, 14);
        p.setPen(Theme::Amber);
        p.drawText(textRect, Qt::AlignCenter, label);
        p.setPen(Qt::NoPen);
        p.setBrush(Theme::Amber);
    }

    // 释放临界点：向下箭头 + V_release=X.XXV
    if (m_hasRelease) {
        double rx = xFor(m_releaseStep);
        double ry = yFor(m_releaseVoltage);
        // 绘制向下三角形
        QPolygonF arrow;
        arrow << QPointF(rx, ry + arrowH)
              << QPointF(rx - arrowHalfW, ry)
              << QPointF(rx + arrowHalfW, ry);
        p.drawPolygon(arrow);
        // 文字标注
        QString label = QString("V_release=%1V").arg(m_releaseVoltage, 0, 'f', 2);
        int tw = fm.horizontalAdvance(label);
        QRectF textRect(rx - tw / 2.0, ry + arrowH + textOffset, tw, 14);
        p.setPen(Theme::Amber);
        p.drawText(textRect, Qt::AlignCenter, label);
    }

    // 7. 当前步高亮：虚线竖线标出最新 stepIndex
    int currentStep = m_points.last().stepIndex;
    double curX = xFor(currentStep);
    if (curX >= plot.left() && curX <= plot.right()) {
        p.setPen(QPen(Theme::Amber, 1.6, Qt::DashLine));
        p.drawLine(QPointF(curX, plot.top()), QPointF(curX, plot.bottom()));
    }
}
