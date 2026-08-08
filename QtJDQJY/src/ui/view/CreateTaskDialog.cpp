/**
 * @file CreateTaskDialog.cpp
 * @brief 新建测试任务对话框实现。
 *
 * Author : LiangJie
 * Created: 2026-05-07
 */
#include "CreateTaskDialog.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QFrame>
#include <QComboBox>
#include <QLineEdit>
#include <QDoubleSpinBox>
#include <QSpinBox>

/**
 * @brief 构造函数：设置窗口标题、模态、最小尺寸，并构建 UI。
 * @param initial 用于初始化控件默认值的测试计划
 * @param parent 父窗口指针
 */
CreateTaskDialog::CreateTaskDialog(const TestPlan &initial, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle("创建任务");
    setModal(true);
    setMinimumSize(800, 560);
    buildUi(initial);
}

/**
 * @brief 创建 GlassPanel 风格卡片容器。
 * @param title 卡片标题
 * @param parent 父控件
 * @return 配置好的 QFrame 指针
 */
static QFrame *makeCard(const QString &title, QWidget *parent)
{
    auto *f = new QFrame(parent);
    f->setObjectName("GlassPanel");
    auto *l = new QVBoxLayout(f);
    l->setContentsMargins(16, 14, 16, 14);
    l->setSpacing(10);
    auto *h = new QLabel(title, f);
    h->setStyleSheet("color:#ebf3ff; font-weight:700; font-size:13px;");
    l->addWidget(h);
    return f;
}

/**
 * @brief 向网格布局添加一行标签+编辑器+单位的辅助函数。
 * @param g 目标网格布局
 * @param row 行号
 * @param label 左侧标签文本
 * @param editor 编辑器控件
 * @param unit 右侧单位文本（可选，为空则不添加）
 */
static void addField(QGridLayout *g, int row, const QString &label, QWidget *editor, const QString &unit = QString())
{
    auto *l = new QLabel(label, editor->parentWidget());
    l->setStyleSheet("color:#8ea6c7; font-size:11px;");
    g->addWidget(l, row, 0);
    g->addWidget(editor, row, 1);
    if (!unit.isEmpty()) {
        auto *u = new QLabel(unit, editor->parentWidget());
        u->setStyleSheet("color:#8ea6c7; font-size:10px; font-family:'JetBrains Mono';");
        g->addWidget(u, row, 2);
    }
}

/**
 * @brief 构建对话框完整 UI：页眉、三卡片网格、页脚。
 * @param init 用于初始化各编辑器默认值的测试计划
 */
void CreateTaskDialog::buildUi(const TestPlan &init)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 18, 18, 18);
    root->setSpacing(14);

    // ===== 页眉：左侧标题 + 右侧关闭按钮 =====
    auto *headRow = new QHBoxLayout();
    auto *titles = new QVBoxLayout();
    auto *t1 = new QLabel("创建任务", this);
    t1->setStyleSheet("color:#ebf3ff; font-size:18px; font-weight:700;");
    auto *t2 = new QLabel(
        "在弹框中完成型号选择、程控电压参数与轮询次数；保存后主屏自动进入识别 / 升压状态展示。", this);
    t2->setStyleSheet("color:#8ea6c7; font-size:11px;");
    t2->setWordWrap(true);
    titles->addWidget(t1); titles->addWidget(t2);
    headRow->addLayout(titles, 1);
    auto *btnX = new QPushButton("✕", this);
    btnX->setFixedSize(36, 36);
    connect(btnX, &QPushButton::clicked, this, &QDialog::reject);
    headRow->addWidget(btnX, 0, Qt::AlignTop);
    root->addLayout(headRow);

    // ===== 三卡片网格布局 =====
    auto *cards = new QGridLayout();
    cards->setHorizontalSpacing(12);
    cards->setVerticalSpacing(12);
    root->addLayout(cards, 1);

    // 卡片 1：型号选择（左上）
    auto *card1 = makeCard("型号选择", this);
    auto *g1 = new QGridLayout();
    g1->setHorizontalSpacing(8); g1->setVerticalSpacing(10);
    g1->setColumnMinimumWidth(0, 100);
    g1->setColumnStretch(1, 1);
    m_model = new QComboBox(card1);
    // 当前装置仅开放JZC32F-24DC，其他型号不进入任务创建流程。
    m_model->addItem(QStringLiteral("JZC32F-24DC"));
    m_model->setCurrentText(QStringLiteral("JZC32F-24DC"));
    addField(g1, 0, "继电器型号", m_model);
    m_lot = new QLineEdit(init.lotNumber, card1);
    addField(g1, 1, "批次号", m_lot);
    m_taskMode = new QComboBox(card1);
    m_taskMode->addItems({"标准检验", "快速复检", "型号校准"});
    m_taskMode->setCurrentText(init.taskMode);
    addField(g1, 2, "任务模式", m_taskMode);
    qobject_cast<QVBoxLayout*>(card1->layout())->addLayout(g1);
    cards->addWidget(card1, 0, 0);

    // 卡片 2：轮询测试次数（右上）
    auto *card2 = makeCard("轮询测试次数", this);
    auto *g2 = new QGridLayout();
    g2->setHorizontalSpacing(8); g2->setVerticalSpacing(10);
    g2->setColumnMinimumWidth(0, 100);
    g2->setColumnStretch(1, 1);
    m_rounds = new QSpinBox(card2); m_rounds->setRange(1, 50); m_rounds->setValue(init.rounds);
    addField(g2, 0, "测试轮次", m_rounds, "轮");
    m_interval = new QSpinBox(card2); m_interval->setRange(0, 60000); m_interval->setSingleStep(50); m_interval->setValue(init.intervalMs);
    addField(g2, 1, "每轮间隔", m_interval, "ms");
    m_avgMode = new QComboBox(card2);
    m_avgMode->addItems({"多轮平均 + 离散度提醒", "中位数", "最近一轮"});
    m_avgMode->setCurrentText(init.averageMode);
    addField(g2, 2, "平均模式", m_avgMode);
    qobject_cast<QVBoxLayout*>(card2->layout())->addLayout(g2);
    cards->addWidget(card2, 0, 1);

    // 卡片 3：程控电压参数（底部通栏）
    auto *card3 = makeCard("程控电压参数", this);
    auto *g3 = new QGridLayout();
    g3->setHorizontalSpacing(8); g3->setVerticalSpacing(10);
    g3->setColumnMinimumWidth(0, 100);
    g3->setColumnStretch(1, 1);
    g3->setColumnMinimumWidth(3, 100);
    g3->setColumnStretch(4, 1);
    // 电压参数：起始/终止/步进
    m_startV = new QDoubleSpinBox(card3); m_startV->setRange(0, 60); m_startV->setDecimals(2); m_startV->setSingleStep(0.05); m_startV->setValue(init.startVoltage);
    m_endV   = new QDoubleSpinBox(card3); m_endV->setRange(0, 60); m_endV->setDecimals(2); m_endV->setSingleStep(0.05); m_endV->setValue(init.endVoltage);
    m_stepV  = new QDoubleSpinBox(card3); m_stepV->setRange(0.01, 5.0); m_stepV->setDecimals(2); m_stepV->setSingleStep(0.01); m_stepV->setValue(init.stepVoltage);
    // 保护电流与策略
    m_protect = new QDoubleSpinBox(card3); m_protect->setRange(0.01, 10.0); m_protect->setDecimals(2); m_protect->setSingleStep(0.05); m_protect->setValue(init.protectAmp);
    m_sweep = new QComboBox(card3);
    m_sweep->addItems({"线性升压 + 临界点细扫", "线性升压", "二分法寻临界"});
    m_sweep->setCurrentText(init.sweepStrategy);
    m_autoId = new QComboBox(card3);
    m_autoId->addItems({"启用触点个数自动识别", "禁用 — 使用型号库"});
    m_autoId->setCurrentIndex(init.autoIdentify ? 0 : 1);

    // 两列并排字段辅助 lambda
    auto fieldRC = [&](int row, int col, const QString &label, QWidget *w, const QString &unit) {
        auto *l = new QLabel(label, card3);
        l->setStyleSheet("color:#8ea6c7; font-size:11px;");
        g3->addWidget(l, row, col * 3 + 0);
        g3->addWidget(w, row, col * 3 + 1);
        if (!unit.isEmpty()) {
            auto *u = new QLabel(unit, card3);
            u->setStyleSheet("color:#8ea6c7; font-size:10px; font-family:'JetBrains Mono';");
            g3->addWidget(u, row, col * 3 + 2);
        }
    };
    fieldRC(0, 0, "起始电压", m_startV, "V");
    fieldRC(0, 1, "终止电压", m_endV,   "V");
    fieldRC(1, 0, "步进电压", m_stepV,  "V");
    fieldRC(1, 1, "保护电流", m_protect, "A");
    fieldRC(2, 0, "扫描策略", m_sweep,  "");
    fieldRC(2, 1, "自动识别", m_autoId, "");
    qobject_cast<QVBoxLayout*>(card3->layout())->addLayout(g3);
    cards->addWidget(card3, 1, 0, 1, 2);

    // ===== 页脚：提示文本 + 取消/保存按钮 =====
    auto *foot = new QHBoxLayout();
    auto *hint = new QLabel(
        "保存后主视图将切换到「实验工作台」，中间大图自动进入继电器识别 / 升压状态。", this);
    hint->setStyleSheet("color:#8ea6c7; font-size:10px;");
    hint->setWordWrap(true);
    foot->addWidget(hint, 1);
    auto *btnCancel = new QPushButton("取消", this);
    btnCancel->setObjectName("GhostBtn");
    auto *btnSave = new QPushButton("保存任务", this);
    btnSave->setObjectName("SolidBtn");
    foot->addWidget(btnCancel);
    foot->addWidget(btnSave);
    root->addLayout(foot);

    connect(btnCancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(btnSave, &QPushButton::clicked, this, &QDialog::accept);
}

/**
 * @brief 收集所有控件当前值，组装为 TestPlan 返回。
 * @return 用户配置的完整测试计划
 */
TestPlan CreateTaskDialog::plan() const
{
    TestPlan p;
    p.modelName     = m_model->currentText();
    p.lotNumber     = m_lot->text();
    p.taskMode      = m_taskMode->currentText();
    p.rounds        = m_rounds->value();
    p.intervalMs    = m_interval->value();
    p.averageMode   = m_avgMode->currentText();
    p.startVoltage  = m_startV->value();
    p.endVoltage    = m_endV->value();
    p.stepVoltage   = m_stepV->value();
    p.protectAmp    = m_protect->value();
    p.sweepStrategy = m_sweep->currentText();
    p.autoIdentify  = (m_autoId->currentIndex() == 0);
    return p;
}
