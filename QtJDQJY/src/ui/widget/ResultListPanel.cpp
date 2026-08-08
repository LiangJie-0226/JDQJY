/**
 * @file ResultListPanel.cpp
 * @brief 测试结果列表与迷你趋势图控件实现。
 *
 * Author : LiangJie
 * Created: 2026-05-07
 */
#include "ResultListPanel.h"
#include "ui/Theme.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QPainter>
#include <QPainterPath>
#include <QFrame>
#include <QStyle>

/**
 * @brief 内部自绘趋势迷你图（Sparkline）。
 *
 * 维护两组双精度浮点序列 m_a（吸合电压）与 m_b（动作时间），
 * 最大保留 40 个点，超出时从头部移除。绘制时以归一化坐标
 * 映射到组件矩形内，并用 Cyan / Amber 双色线条呈现。
 */
class SparkWidget : public QWidget
{
public:
    explicit SparkWidget(QWidget *parent = nullptr) : QWidget(parent) { setMinimumHeight(72); }

    /**
     * @brief 追加一对数据点。
     * @param a 吸合电压
     * @param b 动作时间
     */
    void appendPair(double a, double b) {
        m_a.append(a); m_b.append(b);
        while (m_a.size() > 40) { m_a.removeFirst(); m_b.removeFirst(); }
        update();
    }

    /** @brief 清空所有数据并触发重绘。 */
    void clear() { m_a.clear(); m_b.clear(); update(); }

protected:
    /**
     * @brief 自绘事件：绘制圆角底板 + 双曲线。
     *
     * 对每组数据分别计算 min/max 进行归一化，
     * 若极值相等则默认 yRatio 为 0.5 避免除零。
     */
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QRect r = rect();
        p.setPen(QPen(Theme::Line, 1));
        p.setBrush(QColor(255, 255, 255, 6));
        p.drawRoundedRect(r.adjusted(0, 0, -1, -1), 12, 12);

        if (m_a.size() < 2) return;
        auto path = [&](const QVector<double> &v, double mn, double mx) {
            QPainterPath pp;
            for (int i = 0; i < v.size(); ++i) {
                double xR = double(i) / double(v.size() - 1);
                double yR = mx == mn ? 0.5 : (v[i] - mn) / (mx - mn);
                yR = qBound(0.0, yR, 1.0);
                QPointF pt(r.left() + 8 + xR * (r.width() - 16),
                           r.bottom() - 8 - yR * (r.height() - 16));
                if (i == 0) pp.moveTo(pt); else pp.lineTo(pt);
            }
            return pp;
        };
        double mna = *std::min_element(m_a.constBegin(), m_a.constEnd());
        double mxa = *std::max_element(m_a.constBegin(), m_a.constEnd());
        double mnb = *std::min_element(m_b.constBegin(), m_b.constEnd());
        double mxb = *std::max_element(m_b.constBegin(), m_b.constEnd());
        p.setPen(QPen(Theme::Cyan, 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path(m_a, mna, mxa));
        p.setPen(QPen(Theme::Amber, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path(m_b, mnb, mxb));
    }

private:
    QVector<double> m_a, m_b; /**< 双缓冲序列，分别对应吸合电压与动作时间 */
};

/**
 * @brief 构造函数：搭建三段式右栏布局。
 * @param parent 父窗口指针
 *
 * 依次构造：
 * 1. 计算结果区 — 7 个预置行（3 GLOBAL + 4 PAIR）；
 * 2. 型号库标准区 — 6 条硬编码标准；
 * 3. 趋势图区 — SparkWidget + 标题栏。
 */
ResultListPanel::ResultListPanel(QWidget *parent)
    : QWidget(parent)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(8);

    m_resultsWrap = new QWidget(this);
    auto *rl = new QVBoxLayout(m_resultsWrap);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->setSpacing(6);
    root->addWidget(m_resultsWrap);

    auto seedRow = [&](const QString &grp, const QString &desc, const QString &val, const QString &color) {
        Row row = makeRow(grp, desc, val, color);
        m_rows.append(row);
        m_rowIndex[grp + "/" + desc] = m_rows.size() - 1;
        rl->addWidget(row.frame);
    };
    seedRow("GLOBAL", "吸合电压", "--", "dim");
    seedRow("GLOBAL", "释放电压", "--", "dim");
    seedRow("GLOBAL", "线圈电阻", "--", "dim");
    seedRow("PAIR-1", "触点电压 / 触点电阻 / 动作时间", "-- / -- / --", "dim");
    seedRow("PAIR-2", "触点电压 / 触点电阻 / 动作时间", "-- / -- / --", "dim");
    seedRow("PAIR-3", "触点电压 / 触点电阻 / 动作时间", "-- / -- / --", "dim");
    seedRow("PAIR-4", "触点电压 / 触点电阻 / 动作时间", "-- / -- / --", "dim");

    // Standards section
    auto *sub = new QHBoxLayout();
    auto *l1 = new QLabel("型号库标准", this);
    l1->setStyleSheet("color:#ebf3ff; font-weight:600; font-size:11px;");
    auto *l2 = new QLabel("HF115F-DC5V-4C", this);
    l2->setStyleSheet("color:#8ea6c7; font-size:10px; font-family:'JetBrains Mono';");
    sub->addWidget(l1); sub->addStretch(); sub->addWidget(l2);
    root->addLayout(sub);

    m_stdWrap = new QWidget(this);
    auto *sw = new QVBoxLayout(m_stdWrap);
    sw->setContentsMargins(0, 0, 0, 0);
    sw->setSpacing(6);
    root->addWidget(m_stdWrap);
    addStandardRow("吸合电压", "标准上限", "≤ 3.75V");
    addStandardRow("释放电压", "标准下限", "≥ 0.50V");
    addStandardRow("线圈电阻", "标准范围", "70.0 ~ 100.0Ω");
    addStandardRow("触点电压", "每对参考", "3.40 ~ 3.55V");
    addStandardRow("触点电阻", "每对上限", "≤ 100.0mΩ");
    addStandardRow("动作时间", "每对上限", "≤ 10.0ms");

    // Trend
    auto *tHead = new QHBoxLayout();
    auto *tl = new QLabel("吸合电压 / 动作时间趋势", this);
    tl->setStyleSheet("color:#ebf3ff; font-weight:600; font-size:11px;");
    auto *tr = new QLabel("最近 8 轮", this);
    tr->setStyleSheet("color:#8ea6c7; font-size:10px;");
    tHead->addWidget(tl); tHead->addStretch(); tHead->addWidget(tr);
    root->addLayout(tHead);

    m_spark = new SparkWidget(this);
    root->addWidget(m_spark);
    root->addStretch();
}

/**
 * @brief 创建单个结果行 UI。
 * @param name      左侧分组名（如 "GLOBAL"）
 * @param desc      中间描述（如 "吸合电压"）
 * @param valueText 右侧初始数值文本
 * @param color     数值颜色标识，决定 QLabel 的 objectName
 * @return Row 结构体，包含 frame 及三个子标签
 */
ResultListPanel::Row ResultListPanel::makeRow(const QString &name, const QString &desc,
                                              const QString &valueText, const QString &color)
{
    Row row;
    row.frame = new QFrame(this);
    row.frame->setObjectName("ResultRow");
    auto *h = new QHBoxLayout(row.frame);
    h->setContentsMargins(12, 8, 12, 8);
    h->setSpacing(10);

    row.name = new QLabel(name, row.frame);
    row.name->setStyleSheet("color:#8ea6c7; font-family:'JetBrains Mono'; font-size:10px;");
    row.name->setMinimumWidth(64);

    row.desc = new QLabel(desc, row.frame);
    row.desc->setStyleSheet("color:#ebf3ff; font-size:11px;");
    row.desc->setWordWrap(false);

    row.value = new QLabel(valueText, row.frame);
    row.value->setObjectName(color == "lime" ? "ValueLime"
                            : color == "amber" ? "ValueAmber"
                            : color == "red" ? "ValueRed" : "ValueDim");
    row.value->setStyleSheet("font-size:11px;");
    row.value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

    h->addWidget(row.name);
    h->addWidget(row.desc, 1);
    h->addWidget(row.value);
    return row;
}

/**
 * @brief 向型号库标准区追加一行。
 * @param name  标准项名称
 * @param desc  标准描述
 * @param range 范围文本，右侧以 Cyan 色显示
 */
void ResultListPanel::addStandardRow(const QString &name, const QString &desc, const QString &range)
{
    auto *frame = new QFrame(m_stdWrap);
    frame->setObjectName("ResultRow");
    auto *h = new QHBoxLayout(frame);
    h->setContentsMargins(10, 7, 10, 7);
    h->setSpacing(10);
    auto *k = new QLabel(name, frame);
    k->setStyleSheet("color:#8ea6c7; font-family:'JetBrains Mono'; font-size:10px;");
    k->setMinimumWidth(70);
    auto *d = new QLabel(desc, frame);
    d->setStyleSheet("color:#ebf3ff; font-size:11px;");
    auto *v = new QLabel(range, frame);
    v->setObjectName("ValueCyan");
    v->setStyleSheet("font-size:11px;");
    v->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    h->addWidget(k); h->addWidget(d, 1); h->addWidget(v);
    m_stdWrap->layout()->addWidget(frame);
}

/**
 * @brief 更新指定结果行的数值与颜色。
 * @param group     分组名
 * @param desc      描述名
 * @param valueText 新数值文本
 * @param color     新颜色标识
 *
 * 通过 group + "/" + desc 组合 key 查找对应行；
 * 找到后更新 value 文本并重设 objectName，再调用 unpolish/polish
 * 使 QSS 新样式生效。
 */
void ResultListPanel::setResult(const QString &group, const QString &desc, const QString &valueText, const QString &color)
{
    QString key = group + "/" + desc;
    if (!m_rowIndex.contains(key)) return;
    auto &row = m_rows[m_rowIndex[key]];
    row.value->setText(valueText);
    row.value->setObjectName(color == "lime" ? "ValueLime"
                            : color == "amber" ? "ValueAmber"
                            : color == "red" ? "ValueRed" : "ValueDim");
    row.value->style()->unpolish(row.value);
    row.value->style()->polish(row.value);
}

/**
 * @brief 重置所有结果行为默认状态。
 *
 * PAIR 行恢复为 "-- / -- / --"，GLOBAL 行恢复为 "--"；
 * 所有数值颜色重置为暗淡色（ValueDim）。
 */
void ResultListPanel::resetResults()
{
    for (auto &r : m_rows) {
        if (r.name->text().startsWith("PAIR"))
            r.value->setText("-- / -- / --");
        else
            r.value->setText("--");
        r.value->setObjectName("ValueDim");
        r.value->style()->unpolish(r.value);
        r.value->style()->polish(r.value);
    }
}

/**
 * @brief 预留接口：动态设置型号库标准（当前未实现）。
 */
void ResultListPanel::setStandard(const QString &, const QString &, const QString &)
{
    // Future: drive from RelayTemplate
}

/**
 * @brief 向趋势图追加一对数据。
 * @param pickupV 吸合电压
 * @param actMs   动作时间（毫秒）
 */
void ResultListPanel::appendTrend(double pickupV, double actMs)
{
    m_spark->appendPair(pickupV, actMs);
}

/**
 * @brief 清空趋势图所有数据。
 */
void ResultListPanel::resetTrend()
{
    m_spark->clear();
}
