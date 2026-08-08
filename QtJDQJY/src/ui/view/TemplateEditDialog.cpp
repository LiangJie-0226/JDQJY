/**
 * @file TemplateEditDialog.cpp
 * @brief TemplateEditDialog 实现：三标签页表单 + 子表 / 案例联动持久化。
 *
 * Author : LiangJie
 * Created: 2026-04-29
 * Updated: 2026-05-06
 */
#include "TemplateEditDialog.h"
#include "model/RelayTemplate.h"
#include "model/TemplateItem.h"
#include "model/TemplateItemConfig.h"
#include "model/TestCase.h"
#include "service/TemplateService.h"
#include "persist/Repository/TemplateRepo.h"
#include "persist/Repository/TestCaseRepo.h"

#include <QTabWidget>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QMap>
#include <QHash>
#include <QSet>
#include <QPair>
#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QTextEdit>
#include <QComboBox>
#include <QPushButton>
#include <QToolButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QListWidget>
#include <QListWidgetItem>
#include <QCheckBox>
#include <QMessageBox>
#include <QMenu>

// ───────────────────────────────────────────────────────────────────────────
// 测试指标元数据（按 bit 索引，用于 UI 显示范围/分辨率/精度）
// ───────────────────────────────────────────────────────────────────────────
struct TestItemDef {
    int   bit;
    const char *code;
    const char *name;
    const char *unit;
    const char *range;
    const char *resolution;
    const char *accuracy;
};

static const TestItemDef TEST_ITEMS[12] = {
    {0, "COIL_POWER",      "线圈功率",   "W",  "0.05 ~ 6 W",     "0.001 W",  "±0.01 W"},
    {1, "COIL_IMPEDANCE",  "线圈阻抗",   "Ω",  "0.01 Ω ~ 20 MΩ", "0.01 Ω",   "±0.1 Ω"},
    {2, "PICKUP_VOLTAGE",  "吸合电压",   "V",  "±20% 额定",       "0.001 V",  "±0.01 V"},
    {3, "HOLD_VOLTAGE",    "保持电压",   "V",  "±20% 额定",       "0.001 V",  "±0.01 V"},
    {4, "RELEASE_VOLTAGE", "释放电压",   "V",  "±20% 额定",       "0.001 V",  "±0.01 V"},
    {5, "CONTACT_RESIST",  "接触电阻",   "mΩ", "1 ~ 500 mΩ",     "0.1 mΩ",   "±0.5 mΩ"},
    {6, "PICKUP_TIME",     "吸合时间",   "ms", "1 ~ 10 ms",      "0.001 ms", "±0.01 ms"},
    {7, "RELEASE_TIME",    "释放时间",   "ms", "1 ~ 10 ms",      "0.001 ms", "±0.01 ms"},
    {8,  "PICKUP_BOUNCE_TIME",  "吸合回跳时间", "ms", "0 ~ 10 ms", "0.001 ms", "±0.01 ms"},
    {9,  "PICKUP_BREAK_TIME",   "吸合断开时间", "ms", "0 ~ 20 ms", "0.001 ms", "±0.01 ms"},
    {10, "RELEASE_BREAK_TIME",  "释放断开时间", "ms", "0 ~ 20 ms", "0.001 ms", "±0.01 ms"},
    {11, "RELEASE_BOUNCE_TIME", "释放回跳时间", "ms", "0 ~ 10 ms", "0.001 ms", "±0.01 ms"},
};
static const int DEFAULT_REQUIRED = 0x35;   // bits 0,2,4,5

static const TestItemDef *findTestItemDef(int bit)
{
    if (bit >= 0 && bit < 12) return &TEST_ITEMS[bit];
    return nullptr;
}

// 表②列索引
enum ItemCol { IC_NAME = 0, IC_RANGE, IC_PREC, IC_ENA, IC_REQ, IC_MIN, IC_MAX, IC_COUNT };

/**
 * @brief 创建测试指标表格使用的居中勾选按钮。
 *
 * 不使用QTableWidgetItem自带的复选框，避免Windows高DPI环境下焦点框被
 * 拉伸到整行高度。QToolButton不受全局QPushButton最小宽度规则影响。
 */
static QWidget *createMetricCheckCell(bool checked, QWidget *parent)
{
    auto *cell = new QWidget(parent);
    auto *layout = new QHBoxLayout(cell);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *button = new QToolButton(cell);
    button->setObjectName(QStringLiteral("MetricCheckButton"));
    button->setCheckable(true);
    button->setChecked(checked);
    button->setFixedSize(22, 22);
    button->setCursor(Qt::PointingHandCursor);
    button->setText(checked ? QStringLiteral("✓") : QString());
    button->setStyleSheet(QStringLiteral(
        "QToolButton#MetricCheckButton{padding:0;border:1px solid rgba(84,143,255,80);"
        "border-radius:5px;background:rgba(8,17,31,180);color:#ffffff;font-size:14px;}"
        "QToolButton#MetricCheckButton:hover{border-color:rgba(85,216,255,160);}"
        "QToolButton#MetricCheckButton:checked{background:rgba(85,216,255,70);"
        "border-color:rgba(85,216,255,180);}"));
    QObject::connect(button, &QToolButton::toggled, button, [button](bool value) {
        button->setText(value ? QStringLiteral("✓") : QString());
    });

    layout->addStretch();
    layout->addWidget(button);
    layout->addStretch();
    return cell;
}

/** @brief 读取测试指标表格中自定义勾选按钮的状态。 */
static bool metricCheckState(const QTableWidget *table, int row, int column)
{
    if (!table) return false;
    auto *cell = table->cellWidget(row, column);
    auto *button = cell ? cell->findChild<QToolButton *>(QStringLiteral("MetricCheckButton")) : nullptr;
    return button && button->isChecked();
}

// ───────────────────────────────────────────────────────────────────────────
// 辅助：给 QGridLayout 添加一行标签 + 控件 (+ 单位)
// ───────────────────────────────────────────────────────────────────────────
static void addRow(QGridLayout *g, int row, const QString &label,
                   QWidget *editor, const QString &unit = {})
{
    auto *l = new QLabel(label, editor->parentWidget());
    l->setStyleSheet("color:#8ea6c7; font-size:11px;");
    g->addWidget(l, row, 0);
    g->addWidget(editor, row, 1);
    if (!unit.isEmpty()) {
        auto *u = new QLabel(unit, editor->parentWidget());
        u->setStyleSheet("color:#8ea6c7; font-size:10px; font-family:'JetBrains Mono','Consolas',monospace;");
        g->addWidget(u, row, 2);
    }
}

// ───────────────────────────────────────────────────────────────────────────
// 构造
// ───────────────────────────────────────────────────────────────────────────
TemplateEditDialog::TemplateEditDialog(const RelayTemplate *initial,
                                       TemplateService *service,
                                       QWidget *parent)
    : QDialog(parent), m_svc(service)
{
    setWindowTitle(initial ? QString("编辑 — %1").arg(
        initial->code().isEmpty() ? initial->modelName() : initial->code())
                           : "新增继电器类型");
    setModal(true);
    // 指标表格包含8列，保证常用分辨率下无需横向滚动即可完整显示。
    setMinimumSize(1080, 620);
    buildUi(initial);
}

void TemplateEditDialog::buildUi(const RelayTemplate *initial)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(20, 18, 20, 18);
    root->setSpacing(12);

    auto *titleLbl = new QLabel(
        initial ? QString("编辑型号 #%1").arg(initial->id()) : "新增继电器类型", this);
    titleLbl->setStyleSheet("color:#ebf3ff; font-size:18px; font-weight:700;");
    root->addWidget(titleLbl);

    auto *tabs = new QTabWidget(this);
    tabs->setDocumentMode(true);

    auto *tabBasic = new QWidget();
    auto *tabItems = new QWidget();
    auto *tabCases = new QWidget();
    tabs->addTab(tabBasic, "基本信息");
    tabs->addTab(tabItems, "测试项目");
    tabs->addTab(tabCases, "关联案例");

    buildTabBasic(tabBasic, initial);
    buildTabItems(tabItems, initial);
    buildTabCases(tabCases, initial);

    root->addWidget(tabs, 1);

    auto *foot = new QHBoxLayout();
    auto *btnCancel = new QPushButton("取消", this);
    btnCancel->setObjectName("GhostBtn");
    auto *btnSave = new QPushButton("保存", this);
    btnSave->setObjectName("SolidBtn");
    foot->addStretch();
    foot->addWidget(btnCancel);
    foot->addWidget(btnSave);
    root->addLayout(foot);

    connect(btnCancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(btnSave,   &QPushButton::clicked, this, [this] {
        if (m_code->text().trimmed().isEmpty()) {
            QMessageBox::warning(this, "校验失败", "型号编码不能为空。");
            return;
        }
        if (m_voltageType->currentData().toString().isEmpty()) {
            QMessageBox::warning(this, "校验失败", "请选择电压类型。");
            return;
        }
        QString metricError;
        if (!validateCaseMetrics(&metricError)) {
            QMessageBox::warning(this, "校验失败", metricError);
            return;
        }
        accept();
    });
}

// ───────────────────────────────────────────────────────────────────────────
// 标签页①：基本信息 + 阈值
// ───────────────────────────────────────────────────────────────────────────
void TemplateEditDialog::buildTabBasic(QWidget *tab, const RelayTemplate *initial)
{
    auto *sv = new QVBoxLayout(tab);
    sv->setContentsMargins(8, 8, 8, 8);
    sv->setSpacing(12);

    // 分组一：型号规格参数
    auto *secBasic = new QLabel("型号规格参数", tab);
    secBasic->setStyleSheet("color:#7aa3c8; font-size:11px; font-weight:600; text-transform:uppercase;");
    sv->addWidget(secBasic);

    auto *grid = new QGridLayout();
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(10);
    grid->setColumnMinimumWidth(0, 120);
    grid->setColumnStretch(1, 1);

    m_code = new QLineEdit(tab);
    m_code->setPlaceholderText("如 JZC32F-24DC");
    addRow(grid, 0, "型号编码 *", m_code);

    m_modelName = new QLineEdit(tab);
    m_modelName->setPlaceholderText("如 JZC-32F DC24V 中间继电器");
    addRow(grid, 1, "型号名称", m_modelName);

    m_voltageType = new QComboBox(tab);
    for (const auto &v : QStringList{"DC24V","DC48V","DC110V","DC220V","AC24V","AC110V","AC220V"})
        m_voltageType->addItem(v, v);
    connect(m_voltageType, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        static const QMap<QString,double> ratedMap = {
            {"DC24V",24},{"DC48V",48},{"DC110V",110},{"DC220V",220},
            {"AC24V",24},{"AC110V",110},{"AC220V",220}
        };
        m_ratedVoltage->setValue(ratedMap.value(m_voltageType->currentData().toString(), 24.0));
    });
    addRow(grid, 2, "电压类型 *", m_voltageType);

    m_contactGroups = new QSpinBox(tab);
    m_contactGroups->setRange(1, 8);
    addRow(grid, 3, "触点对数", m_contactGroups, "对");

    m_ratedVoltage = new QDoubleSpinBox(tab);
    m_ratedVoltage->setRange(0, 1000); m_ratedVoltage->setDecimals(1);
    addRow(grid, 4, "额定电压", m_ratedVoltage, "V");

    m_ratedCurrent = new QDoubleSpinBox(tab);
    m_ratedCurrent->setRange(0, 100); m_ratedCurrent->setDecimals(4);
    addRow(grid, 5, "额定电流", m_ratedCurrent, "A");

    m_manufacturer = new QLineEdit(tab);
    m_manufacturer->setPlaceholderText("如 OMRON");
    addRow(grid, 6, "制造商", m_manufacturer);

    m_status = new QComboBox(tab);
    m_status->addItem("启用", "ACTIVE");
    m_status->addItem("禁用", "INACTIVE");
    addRow(grid, 7, "状态", m_status);

    sv->addLayout(grid);

    auto *lblN = new QLabel("备注", tab);
    lblN->setStyleSheet("color:#8ea6c7; font-size:11px;");
    sv->addWidget(lblN);
    m_notes = new QTextEdit(tab);
    m_notes->setMaximumHeight(60);
    sv->addWidget(m_notes);
    sv->addStretch();

    // 回填
    if (initial) {
        m_code->setText(initial->code());
        m_modelName->setText(initial->modelName());
        const int vi = m_voltageType->findData(initial->voltageType());
        m_voltageType->setCurrentIndex(vi >= 0 ? vi : 0);
        m_contactGroups->setValue(initial->contactGroups());
        m_ratedVoltage->setValue(initial->ratedVoltage());
        m_ratedCurrent->setValue(initial->ratedCurrent());
        m_manufacturer->setText(initial->manufacturer());
        m_status->setCurrentIndex(initial->status() == "ACTIVE" ? 0 : 1);
        m_notes->setPlainText(initial->notes());
    } else {
        m_contactGroups->setValue(4);
        m_ratedVoltage->setValue(24.0);
    }
}

// ───────────────────────────────────────────────────────────────────────────
// 标签页②：测试项目（动态行数，从 template_item 基础表选择）
// ───────────────────────────────────────────────────────────────────────────
void TemplateEditDialog::buildTabItems(QWidget *tab, const RelayTemplate *initial)
{
    auto *sv = new QVBoxLayout(tab);
    sv->setContentsMargins(8, 8, 8, 4);
    sv->setSpacing(6);

    auto *hint = new QLabel(
        "勾选「启用」表示该型号需要测量此项目；勾选「必测」表示判定 FAIL 时必须包含此项。\n"
        "下限 / 上限留 0 表示无限制；接触电阻按 NC / NO 通道分别配置。\n"
        "点击「添加」从指标库中选择测试项目；点击行末「✕」删除该行。", tab);
    hint->setWordWrap(true);
    hint->setStyleSheet("color:#6b7ba4; font-size:11px;");
    sv->addWidget(hint);

    // 加载所有基础定义（用于新增默认 & 添加选择器）
    auto allDefs = TemplateRepo::listItemDefs(this);
    QHash<int, TemplateItem*> defByBit;
    for (auto *d : allDefs) defByBit[d->itemBit()] = d;

    // 加载该型号已有的指标配置
    QList<TemplateItemConfig*> rows;
    if (initial && m_svc && initial->id() >= 0) {
        rows = m_svc->templateItemConfigs(initial->id(), this);
    }

    // 若型号尚无配置（新增），从基础定义创建默认配置
    if (rows.isEmpty()) {
        for (auto *def : allDefs) {
            if (def->itemBit() == 5) {
                // 接触电阻拆 NC/NO
                auto *nc = new TemplateItemConfig(this);
                nc->setDefId(def->id());
                nc->setItemBit(def->itemBit());
                nc->setItemName(def->itemName());
                nc->setUnit(def->unit());
                nc->setChannel("NC");
                if (def->hasMin()) nc->setStdMin(def->stdMin());
                if (def->hasMax()) nc->setStdMax(def->stdMax());
                nc->setEnabled(true);
                nc->setRequired((DEFAULT_REQUIRED >> 5) & 1);
                rows << nc;

                auto *no = new TemplateItemConfig(this);
                no->setDefId(def->id());
                no->setItemBit(def->itemBit());
                no->setItemName(def->itemName());
                no->setUnit(def->unit());
                no->setChannel("NO");
                if (def->hasMin()) no->setStdMin(def->stdMin());
                if (def->hasMax()) no->setStdMax(def->stdMax());
                no->setEnabled(true);
                no->setRequired((DEFAULT_REQUIRED >> 5) & 1);
                rows << no;
            } else {
                auto *it = new TemplateItemConfig(this);
                it->setDefId(def->id());
                it->setItemBit(def->itemBit());
                it->setItemName(def->itemName());
                it->setUnit(def->unit());
                if (def->hasMin()) it->setStdMin(def->stdMin());
                if (def->hasMax()) it->setStdMax(def->stdMax());
                it->setEnabled(true);
                it->setRequired((DEFAULT_REQUIRED >> def->itemBit()) & 1);
                rows << it;
            }
        }
    }

    // 构建表格（动态行数）
    const int COL_DEL = IC_COUNT;  // 新增删除列
    m_itemsTable = new QTableWidget(rows.size(), IC_COUNT + 1, tab);
    m_itemsTable->setHorizontalHeaderLabels(
        {"测试项目", "测量范围", "分辨率 / 精度", "启用", "必测", "下限", "上限", ""});
    m_itemsTable->verticalHeader()->setVisible(false);
    m_itemsTable->setEditTriggers(QAbstractItemView::DoubleClicked
                                | QAbstractItemView::EditKeyPressed);
    m_itemsTable->setSelectionMode(QAbstractItemView::NoSelection);
    m_itemsTable->setShowGrid(true);
    m_itemsTable->horizontalHeader()->setSectionResizeMode(IC_NAME,  QHeaderView::Fixed);
    m_itemsTable->horizontalHeader()->setSectionResizeMode(IC_RANGE, QHeaderView::Fixed);
    m_itemsTable->horizontalHeader()->setSectionResizeMode(IC_PREC,  QHeaderView::Stretch);
    m_itemsTable->horizontalHeader()->setSectionResizeMode(IC_ENA,   QHeaderView::Fixed);
    m_itemsTable->horizontalHeader()->setSectionResizeMode(IC_REQ,   QHeaderView::Fixed);
    m_itemsTable->horizontalHeader()->setSectionResizeMode(IC_MIN,   QHeaderView::Fixed);
    m_itemsTable->horizontalHeader()->setSectionResizeMode(IC_MAX,   QHeaderView::Fixed);
    m_itemsTable->horizontalHeader()->setSectionResizeMode(COL_DEL,  QHeaderView::Fixed);
    m_itemsTable->setColumnWidth(IC_NAME, 168);
    m_itemsTable->setColumnWidth(IC_RANGE, 180);
    m_itemsTable->setColumnWidth(IC_ENA, 64);
    m_itemsTable->setColumnWidth(IC_REQ, 64);
    m_itemsTable->setColumnWidth(IC_MIN, 88);
    m_itemsTable->setColumnWidth(IC_MAX, 88);
    m_itemsTable->setColumnWidth(COL_DEL, 48);
    m_itemsTable->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    // 辅助：填充一行数据
    auto fillRow = [this](int r, TemplateItemConfig *cfg) {
        const int bit = cfg->itemBit();
        const QString channel = cfg->channel();
        const TestItemDef *meta = findTestItemDef(bit);

        // 名称
        QString displayName = cfg->itemName();
        if (!channel.isEmpty()) displayName += " (" + channel + ")";
        auto *nameItem = new QTableWidgetItem(displayName);
        nameItem->setFlags(nameItem->flags() & ~Qt::ItemIsEditable);
        nameItem->setToolTip(QString("bit=%1 channel=%2")
                                 .arg(bit)
                                 .arg(channel.isEmpty() ? QStringLiteral("—") : channel));
        nameItem->setData(Qt::UserRole,     bit);
        nameItem->setData(Qt::UserRole + 1, channel);
        nameItem->setData(Qt::UserRole + 2, cfg->unit());
        nameItem->setData(Qt::UserRole + 3, cfg->itemName());
        m_itemsTable->setItem(r, IC_NAME, nameItem);
        m_itemsTable->setRowHeight(r, 48);

        // 范围 / 分辨率（来自 TEST_ITEMS 元数据）
        if (meta) {
            auto *rangeItem = new QTableWidgetItem(QString::fromUtf8(meta->range));
            rangeItem->setFlags(rangeItem->flags() & ~Qt::ItemIsEditable);
            m_itemsTable->setItem(r, IC_RANGE, rangeItem);

            auto *precItem = new QTableWidgetItem(
                QString("分辨率: %1\n精度: %2")
                    .arg(QString::fromUtf8(meta->resolution))
                    .arg(QString::fromUtf8(meta->accuracy)));
            precItem->setFlags(precItem->flags() & ~Qt::ItemIsEditable);
            m_itemsTable->setItem(r, IC_PREC, precItem);
        } else {
            auto *empty = new QTableWidgetItem("—");
            empty->setFlags(empty->flags() & ~Qt::ItemIsEditable);
            m_itemsTable->setItem(r, IC_RANGE, empty);
            m_itemsTable->setItem(r, IC_PREC,  new QTableWidgetItem("—"));
        }

        // 启用 / 必测
        m_itemsTable->setCellWidget(r, IC_ENA,
                                    createMetricCheckCell(cfg->enabled(), m_itemsTable));
        m_itemsTable->setCellWidget(r, IC_REQ,
                                    createMetricCheckCell(cfg->required(), m_itemsTable));

        // 下限/上限
        auto *minItem = new QTableWidgetItem(
            cfg->hasMin() ? QString::number(cfg->stdMin(), 'g', 8) : QString());
        auto *maxItem = new QTableWidgetItem(
            cfg->hasMax() ? QString::number(cfg->stdMax(), 'g', 8) : QString());
        minItem->setToolTip("留空表示无下限要求");
        maxItem->setToolTip("留空表示无上限要求");
        m_itemsTable->setItem(r, IC_MIN, minItem);
        m_itemsTable->setItem(r, IC_MAX, maxItem);

        // 删除按钮
        auto *deleteCell = new QWidget(m_itemsTable);
        auto *deleteLayout = new QHBoxLayout(deleteCell);
        deleteLayout->setContentsMargins(0, 0, 0, 0);
        auto *delBtn = new QToolButton(deleteCell);
        delBtn->setFixedSize(26, 26);
        delBtn->setText(QStringLiteral("✕"));
        delBtn->setCursor(Qt::PointingHandCursor);
        delBtn->setStyleSheet("QToolButton{ border:none; color:#ff8aa3; font-size:14px; }"
                              "QToolButton:hover{ color:#ff4d6d; background:rgba(255,77,109,24);"
                              "border-radius:5px; }");
        deleteLayout->addStretch();
        deleteLayout->addWidget(delBtn);
        deleteLayout->addStretch();
        connect(delBtn, &QPushButton::clicked, this, [this, r] {
            m_itemsTable->removeRow(r);
        });
        m_itemsTable->setCellWidget(r, COL_DEL, deleteCell);
    };

    for (int r = 0; r < rows.size(); ++r)
        fillRow(r, rows[r]);

    // allDefs 由 QObject 父子机制自动释放（parent=this），不手动 qDeleteAll

    // ── 添加测试项目 按钮 ──
    auto *addRow = new QHBoxLayout();
    addRow->addStretch();
    auto *btnAdd = new QPushButton("+ 添加测试项目", tab);
    btnAdd->setObjectName("GhostBtn");
    addRow->addWidget(btnAdd);
    sv->addLayout(addRow);

    connect(btnAdd, &QPushButton::clicked, this, [this, defByBit, fillRow, tab] {
        // 收集表格中已存在的 bit_channel
        QSet<QString> existingKeys;
        for (int r = 0; r < m_itemsTable->rowCount(); ++r) {
            auto *nameIt = m_itemsTable->item(r, IC_NAME);
            if (!nameIt) continue;
            existingKeys.insert(QString("%1_%2")
                .arg(nameIt->data(Qt::UserRole).toInt())
                .arg(nameIt->data(Qt::UserRole + 1).toString()));
        }

        // 构建候选菜单：基础定义中尚未添加的指标
        QMenu menu(tab);
        bool hasCandidate = false;
        for (auto it = defByBit.begin(); it != defByBit.end(); ++it) {
            auto *def = it.value();
            int bit = def->itemBit();
            if (bit == 5) {
                // 接触电阻：NC / NO 分别检查
                QString keyNc = "5_NC", keyNo = "5_NO";
                bool hasNc = existingKeys.contains(keyNc);
                bool hasNo = existingKeys.contains(keyNo);
                if (!hasNc || !hasNo) {
                    auto *sub = menu.addMenu(def->itemName());
                    if (!hasNc) {
                        sub->addAction("NC", this, [this, def, fillRow] {
                            auto *cfg = new TemplateItemConfig();
                            cfg->setDefId(def->id());
                            cfg->setItemBit(def->itemBit());
                            cfg->setItemName(def->itemName());
                            cfg->setUnit(def->unit());
                            cfg->setChannel("NC");
                            if (def->hasMin()) cfg->setStdMin(def->stdMin());
                            if (def->hasMax()) cfg->setStdMax(def->stdMax());
                            cfg->setEnabled(true);
                            int r = m_itemsTable->rowCount();
                            m_itemsTable->setRowCount(r + 1);
                            fillRow(r, cfg);
                            delete cfg;
                        });
                    }
                    if (!hasNo) {
                        sub->addAction("NO", this, [this, def, fillRow] {
                            auto *cfg = new TemplateItemConfig();
                            cfg->setDefId(def->id());
                            cfg->setItemBit(def->itemBit());
                            cfg->setItemName(def->itemName());
                            cfg->setUnit(def->unit());
                            cfg->setChannel("NO");
                            if (def->hasMin()) cfg->setStdMin(def->stdMin());
                            if (def->hasMax()) cfg->setStdMax(def->stdMax());
                            cfg->setEnabled(true);
                            int r = m_itemsTable->rowCount();
                            m_itemsTable->setRowCount(r + 1);
                            fillRow(r, cfg);
                            delete cfg;
                        });
                    }
                    hasCandidate = true;
                }
            } else {
                QString key = QString("%1_").arg(bit);
                if (!existingKeys.contains(key)) {
                    menu.addAction(def->itemName(), this, [this, def, fillRow] {
                        auto *cfg = new TemplateItemConfig();
                        cfg->setDefId(def->id());
                        cfg->setItemBit(def->itemBit());
                        cfg->setItemName(def->itemName());
                        cfg->setUnit(def->unit());
                        if (def->hasMin()) cfg->setStdMin(def->stdMin());
                        if (def->hasMax()) cfg->setStdMax(def->stdMax());
                        cfg->setEnabled(true);
                        int r = m_itemsTable->rowCount();
                        m_itemsTable->setRowCount(r + 1);
                        fillRow(r, cfg);
                        delete cfg;
                    });
                    hasCandidate = true;
                }
            }
        }
        if (!hasCandidate) {
            QMessageBox::information(tab, "提示", "所有指标已添加，没有可选项。");
            return;
        }
        menu.exec(QCursor::pos());
    });

    sv->addWidget(m_itemsTable, 1);
}

// ───────────────────────────────────────────────────────────────────────────
// 标签页③：关联案例
// ───────────────────────────────────────────────────────────────────────────
void TemplateEditDialog::buildTabCases(QWidget *tab, const RelayTemplate *initial)
{
    auto *sv = new QVBoxLayout(tab);
    sv->setContentsMargins(8, 12, 8, 8);
    sv->setSpacing(10);

    auto *secTitle = new QLabel("已关联测试案例与本型号的执行指标", tab);
    secTitle->setStyleSheet("color:#7aa3c8; font-size:11px; font-weight:600; text-transform:uppercase;");
    sv->addWidget(secTitle);

    auto *content = new QHBoxLayout();
    m_caseList = new QListWidget(tab);
    m_caseList->setSelectionMode(QAbstractItemView::SingleSelection);
    m_caseList->setMinimumHeight(120);
    content->addWidget(m_caseList, 1);

    auto *metricPanel = new QVBoxLayout();
    auto *metricTitle = new QLabel("选中案例执行的测试指标", tab);
    metricTitle->setStyleSheet("color:#8ea6c7; font-size:11px;");
    m_caseMetricList = new QListWidget(tab);
    m_caseMetricList->setSelectionMode(QAbstractItemView::NoSelection);
    m_caseMetricList->setMinimumWidth(320);
    metricPanel->addWidget(metricTitle);
    metricPanel->addWidget(m_caseMetricList, 1);
    content->addLayout(metricPanel, 1);
    sv->addLayout(content, 1);

    auto *btnRow = new QHBoxLayout();
    m_caseAddCombo = new QComboBox(tab);
    m_caseAddCombo->addItem("选择测试案例...", -1);
    auto *btnAdd = new QPushButton("+ 添加", tab);
    auto *btnDel = new QPushButton("移除选中", tab);
    btnDel->setObjectName("DangerBtn");
    btnRow->addWidget(m_caseAddCombo, 1);
    btnRow->addWidget(btnAdd);
    btnRow->addWidget(btnDel);
    sv->addLayout(btnRow);

    auto *footHint = new QLabel(
        "提示：XML只维护案例流程，不保存测试指标。\n"
        "先关联案例，再在右侧选择该型号执行此案例时的指标。", tab);
    footHint->setStyleSheet("color:#6b7ba4; font-size:11px;");
    footHint->setWordWrap(true);
    sv->addWidget(footHint);

    // 加载所有候选案例
    QList<TestCase*> all;
    if (m_svc) all = TestCaseRepo::all(this);
    QSet<int> linked;
    if (initial && m_svc && initial->id() >= 0) {
        const auto ids = m_svc->linkedCaseIds(initial->id());
        for (int id : ids) linked.insert(id);
    }

    for (auto *tc : all) {
        const QString label = QString("%1  v%2").arg(tc->name()).arg(tc->version());
        if (linked.contains(tc->id())) {
            auto *li = new QListWidgetItem(label, m_caseList);
            li->setData(Qt::UserRole, tc->id());
            m_caseMetrics.insert(
                tc->id(), m_svc->caseMetricSelections(initial->id(), tc->id()));
        } else {
            m_caseAddCombo->addItem(label, tc->id());
        }
    }
    qDeleteAll(all);

    connect(btnAdd, &QPushButton::clicked, this, [this] {
        const int id = m_caseAddCombo->currentData().toInt();
        if (id <= 0) return;
        const QString text = m_caseAddCombo->currentText();
        auto *li = new QListWidgetItem(text, m_caseList);
        li->setData(Qt::UserRole, id);
        // 从下拉中移除已加入项
        const int idx = m_caseAddCombo->currentIndex();
        m_caseAddCombo->removeItem(idx);
        m_caseAddCombo->setCurrentIndex(0);
        m_caseMetrics.insert(id, {});
        m_caseList->setCurrentItem(li);
    });
    connect(btnDel, &QPushButton::clicked, this, [this] {
        auto *li = m_caseList->currentItem();
        if (!li) return;
        // 把案例放回下拉
        m_caseAddCombo->addItem(li->text(), li->data(Qt::UserRole).toInt());
        const int id = li->data(Qt::UserRole).toInt();
        if (id == m_currentMetricCaseId) {
            m_currentMetricCaseId = -1;
            m_caseMetricList->clear();
        }
        m_caseMetrics.remove(id);
        delete li;
    });
    connect(m_caseList, &QListWidget::currentItemChanged, this,
            [this](QListWidgetItem *current) {
        commitCurrentCaseMetrics();
        showCaseMetrics(current ? current->data(Qt::UserRole).toInt() : -1);
    });

    if (m_caseList->count() > 0) m_caseList->setCurrentRow(0);
}

QList<TemplateCaseMetricSelection> TemplateEditDialog::availableCaseMetrics() const
{
    QList<TemplateCaseMetricSelection> result;
    if (!m_itemsTable) return result;
    for (int row = 0; row < m_itemsTable->rowCount(); ++row) {
        auto *item = m_itemsTable->item(row, IC_NAME);
        if (!item || !metricCheckState(m_itemsTable, row, IC_ENA)) continue;
        TemplateCaseMetricSelection selection;
        selection.itemBit = item->data(Qt::UserRole).toInt();
        selection.channel = item->data(Qt::UserRole + 1).toString().trimmed().toUpper();
        selection.name = item->data(Qt::UserRole + 3).toString();
        result << selection;
    }
    return result;
}

void TemplateEditDialog::commitCurrentCaseMetrics()
{
    if (m_currentMetricCaseId <= 0 || !m_caseMetricList) return;
    QList<TemplateCaseMetricSelection> selected;
    const auto available = availableCaseMetrics();
    for (int row = 0; row < m_caseMetricList->count(); ++row) {
        auto *item = m_caseMetricList->item(row);
        if (item->checkState() != Qt::Checked) continue;
        const int bit = item->data(Qt::UserRole).toInt();
        for (const auto &metric : available) {
            if (metric.itemBit == bit) selected << metric;
        }
    }
    m_caseMetrics[m_currentMetricCaseId] = selected;
}

void TemplateEditDialog::showCaseMetrics(int caseId)
{
    m_currentMetricCaseId = caseId;
    m_caseMetricList->clear();
    if (caseId <= 0) return;

    QSet<int> checkedBits;
    for (const auto &selection : m_caseMetrics.value(caseId)) {
        checkedBits.insert(selection.itemBit);
    }
    QMap<int, QString> names;
    for (const auto &metric : availableCaseMetrics()) {
        names.insert(metric.itemBit, metric.name);
    }
    for (auto it = names.cbegin(); it != names.cend(); ++it) {
        auto *item = new QListWidgetItem(it.value(), m_caseMetricList);
        item->setData(Qt::UserRole, it.key());
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(checkedBits.contains(it.key()) ? Qt::Checked : Qt::Unchecked);
    }
}

bool TemplateEditDialog::validateCaseMetrics(QString *message)
{
    commitCurrentCaseMetrics();
    if (!m_caseList) return true;
    const auto available = availableCaseMetrics();
    for (int row = 0; row < m_caseList->count(); ++row) {
        auto *caseItem = m_caseList->item(row);
        bool hasAvailableSelection = false;
        for (const auto &selected : m_caseMetrics.value(caseItem->data(Qt::UserRole).toInt())) {
            for (const auto &candidate : available) {
                if (selected.itemBit == candidate.itemBit
                    && selected.channel == candidate.channel) {
                    hasAvailableSelection = true;
                    break;
                }
            }
            if (hasAvailableSelection) break;
        }
        if (!hasAvailableSelection) {
            if (message) {
                *message = QString("请为关联案例「%1」至少选择一个已启用的测试指标。")
                               .arg(caseItem->text());
            }
            return false;
        }
    }
    return true;
}

// ───────────────────────────────────────────────────────────────────────────
// 位掩码聚合
// ───────────────────────────────────────────────────────────────────────────
int TemplateEditDialog::enabledItemsMask() const
{
    int mask = 0;
    if (!m_itemsTable) return 0x1FF;
    for (int r = 0; r < m_itemsTable->rowCount(); ++r) {
        auto *nameIt = m_itemsTable->item(r, IC_NAME);
        if (!nameIt) continue;
        if (metricCheckState(m_itemsTable, r, IC_ENA))
            mask |= (1 << nameIt->data(Qt::UserRole).toInt());
    }
    return mask;
}

int TemplateEditDialog::requiredItemsMask() const
{
    int mask = 0;
    if (!m_itemsTable) return DEFAULT_REQUIRED;
    for (int r = 0; r < m_itemsTable->rowCount(); ++r) {
        auto *nameIt = m_itemsTable->item(r, IC_NAME);
        if (!nameIt) continue;
        if (metricCheckState(m_itemsTable, r, IC_REQ))
            mask |= (1 << nameIt->data(Qt::UserRole).toInt());
    }
    return mask;
}

// ───────────────────────────────────────────────────────────────────────────
// fillTo / persistChildren
// ───────────────────────────────────────────────────────────────────────────
void TemplateEditDialog::fillTo(RelayTemplate *t) const
{
    if (!t) return;
    t->setCode(m_code->text().trimmed());
    t->setModelName(m_modelName->text().trimmed());
    t->setVoltageType(m_voltageType->currentData().toString());
    t->setCoilVoltage(m_voltageType->currentText());
    t->setContactGroups(m_contactGroups->value());
    t->setRatedVoltage(m_ratedVoltage->value());
    t->setRatedCurrent(m_ratedCurrent->value());
    t->setManufacturer(m_manufacturer->text().trimmed());
    t->setStatus(m_status->currentData().toString());
    t->setNotes(m_notes->toPlainText());
}

void TemplateEditDialog::persistChildren(TemplateService *service, int templateId)
{
    if (!service || templateId < 0) return;

    // ── 1. 收集指标配置 ──────────────────────────────────────────
    QList<TemplateItemConfig*> items;
    if (m_itemsTable) {
        for (int r = 0; r < m_itemsTable->rowCount(); ++r) {
            auto *nameIt = m_itemsTable->item(r, IC_NAME);
            if (!nameIt) continue;
            auto *it = new TemplateItemConfig();
            it->setRelayTemplateId(templateId);
            it->setItemBit(nameIt->data(Qt::UserRole).toInt());
            it->setChannel(nameIt->data(Qt::UserRole + 1).toString());
            it->setUnit   (nameIt->data(Qt::UserRole + 2).toString());
            it->setItemName(nameIt->data(Qt::UserRole + 3).toString());
            it->setEnabled(metricCheckState(m_itemsTable, r, IC_ENA));
            it->setRequired(metricCheckState(m_itemsTable, r, IC_REQ));

            const QString minTxt = m_itemsTable->item(r, IC_MIN)->text().trimmed();
            const QString maxTxt = m_itemsTable->item(r, IC_MAX)->text().trimmed();
            bool ok = false;
            if (!minTxt.isEmpty()) {
                const double v = minTxt.toDouble(&ok);
                if (ok) it->setStdMin(v); else it->clearStdMin();
            } else it->clearStdMin();
            if (!maxTxt.isEmpty()) {
                const double v = maxTxt.toDouble(&ok);
                if (ok) it->setStdMax(v); else it->clearStdMax();
            } else it->clearStdMax();

            items << it;
        }
    }
    if (!items.isEmpty()) service->saveTemplateItemConfigs(templateId, items);
    qDeleteAll(items);

    // ── 2. 收集关联案例 ───────────────────────────────────────────
    QList<int> caseIds;
    if (m_caseList) {
        for (int i = 0; i < m_caseList->count(); ++i) {
            const int id = m_caseList->item(i)->data(Qt::UserRole).toInt();
            if (id > 0) caseIds << id;
        }
    }
    service->saveLinkedCases(templateId, caseIds);
    commitCurrentCaseMetrics();
    const auto available = availableCaseMetrics();
    for (int caseId : caseIds) {
        QList<TemplateCaseMetricSelection> normalized;
        for (const auto &selected : m_caseMetrics.value(caseId)) {
            for (const auto &candidate : available) {
                if (selected.itemBit == candidate.itemBit
                    && selected.channel == candidate.channel) {
                    normalized << candidate;
                    break;
                }
            }
        }
        service->saveCaseMetricSelections(templateId, caseId, normalized);
    }
}
