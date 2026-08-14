/**
 * @file TemplateView.cpp
 * @brief TemplateView 实现：玻璃面板 + 工具栏 + 过滤器 + 分页表格 + UIv3 单元渲染。
 *
 * Author : LiangJie
 * Created: 2026-04-29
 * Updated: 2026-05-06
 */
#include "TemplateView.h"
#include "TemplateEditDialog.h"
#include "service/TemplateService.h"
#include "model/RelayTemplate.h"
#include "ui/widget/GlassPanel.h"
#include "ui/widget/PaginationBar.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QToolButton>
#include <QComboBox>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QMessageBox>
#include <QLabel>
#include <QFrame>
#include <QPainter>
#include <QPaintEvent>

// ───────────────────────────────────────────────────────────────────────────
// 表格列索引
// ───────────────────────────────────────────────────────────────────────────
enum ColIndex {
    COL_SEQ = 0, COL_CODE, COL_VOLTAGE, COL_PAIRS,
    COL_COIL, COL_ITEMS, COL_STATUS, COL_ACTION,
    COL_COUNT
};

// 9 项测试指标的中文短名（对应 RelayTemplate.h 位定义）
static const char *const ITEM_SHORT_NAMES[9] = {
    "功率", "阻抗", "吸合", "保持", "释放",
    "接触", "吸时", "释时", "回跳"
};

// 电压类型 → 配色（参考 UIv3 variables.css）
struct VoltageStyle { QString bg; QString fg; QString border; };
static VoltageStyle voltageStyle(const QString &vt)
{
    static const QHash<QString, VoltageStyle> map = {
        {QStringLiteral("DC24V"),  {QStringLiteral("rgba(74,158,255,.18)"),  QStringLiteral("#9ec8ff"), QStringLiteral("rgba(74,158,255,.45)")}},
        {QStringLiteral("DC48V"),  {QStringLiteral("rgba(91,143,255,.18)"),  QStringLiteral("#a3b8ff"), QStringLiteral("rgba(91,143,255,.45)")}},
        {QStringLiteral("DC110V"), {QStringLiteral("rgba(123,111,255,.18)"), QStringLiteral("#beb6ff"), QStringLiteral("rgba(123,111,255,.45)")}},
        {QStringLiteral("DC220V"), {QStringLiteral("rgba(168,123,255,.18)"), QStringLiteral("#cfb6ff"), QStringLiteral("rgba(168,123,255,.45)")}},
        {QStringLiteral("AC24V"),  {QStringLiteral("rgba(245,158,11,.18)"),  QStringLiteral("#ffd07a"), QStringLiteral("rgba(245,158,11,.45)")}},
        {QStringLiteral("AC110V"), {QStringLiteral("rgba(239,140,10,.18)"),  QStringLiteral("#ffc377"), QStringLiteral("rgba(239,140,10,.45)")}},
        {QStringLiteral("AC220V"), {QStringLiteral("rgba(229,90,10,.18)"),   QStringLiteral("#ffa872"), QStringLiteral("rgba(229,90,10,.45)")}},
    };
    static const VoltageStyle fallback{
        QStringLiteral("rgba(143,166,199,.18)"),
        QStringLiteral("#cfdcef"),
        QStringLiteral("rgba(143,166,199,.45)")};
    return map.value(vt, fallback);
}

// ───────────────────────────────────────────────────────────────────────────
// 触点点阵：4 个圆点，前 pairs 个高亮，其余暗
// ───────────────────────────────────────────────────────────────────────────
class ContactDots : public QWidget {
public:
    explicit ContactDots(int pairs, QWidget *parent = nullptr)
        : QWidget(parent), m_pairs(qBound(0, pairs, 4))
    {
        setFixedHeight(28);
        setFixedWidth(80);
    }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const int dot = 10, gap = 6;
        const int total = 4 * dot + 3 * gap;
        int x = (width() - total) / 2;
        const int y = (height() - dot) / 2;
        for (int i = 0; i < 4; ++i) {
            QColor c = (i < m_pairs) ? QColor("#55d8ff") : QColor(255, 255, 255, 30);
            p.setBrush(c); p.setPen(Qt::NoPen);
            p.drawRoundedRect(QRect(x, y, dot, dot), 3, 3);
            x += dot + gap;
        }
    }
private:
    int m_pairs = 0;
};

// ───────────────────────────────────────────────────────────────────────────
// 单元构造辅助
// ───────────────────────────────────────────────────────────────────────────
static QWidget *buildVoltageBadge(const QString &vt, QWidget *parent)
{
    auto *wrap = new QWidget(parent);
    auto *lay = new QHBoxLayout(wrap);
    lay->setContentsMargins(6, 4, 6, 4);
    lay->setSpacing(0);
    lay->addStretch();
    auto *lbl = new QLabel(vt, wrap);
    const VoltageStyle s = voltageStyle(vt);
    lbl->setStyleSheet(QStringLiteral(
        "QLabel{ padding:3px 12px; border-radius:11px;"
        " background:%1; color:%2; border:1px solid %3;"
        " font: 600 11px 'JetBrains Mono','Consolas',monospace; letter-spacing:0.4px; }"
    ).arg(s.bg).arg(s.fg).arg(s.border));
    lay->addWidget(lbl);
    lay->addStretch();
    return wrap;
}

static QWidget *buildContactCell(int pairs, QWidget *parent)
{
    auto *wrap = new QWidget(parent);
    auto *lay = new QVBoxLayout(wrap);
    lay->setContentsMargins(6, 6, 6, 6);
    lay->setSpacing(2);
    lay->addWidget(new ContactDots(pairs, wrap), 0, Qt::AlignHCenter);
    auto *txt = new QLabel(QString("%1 对").arg(pairs), wrap);
    txt->setAlignment(Qt::AlignCenter);
    txt->setStyleSheet("color:#8ea6c7; font-size:10px;");
    lay->addWidget(txt);
    return wrap;
}

static QWidget *buildItemsCell(int enabledMask, int requiredMask, QWidget *parent)
{
    auto *wrap = new QWidget(parent);
    auto *lay = new QVBoxLayout(wrap);
    lay->setContentsMargins(6, 6, 6, 6);
    lay->setSpacing(4);

    auto *tags = new QWidget(wrap);
    auto *tagLay = new QHBoxLayout(tags);
    tagLay->setContentsMargins(0, 0, 0, 0);
    tagLay->setSpacing(4);

    int enabled = 0, required = 0;
    QList<int> shown;
    for (int b = 0; b < 9; ++b) {
        if (enabledMask  >> b & 1) ++enabled;
        if (requiredMask >> b & 1) ++required;
    }
    for (int b = 0; b < 9 && shown.size() < 4; ++b)
        if (enabledMask >> b & 1) shown << b;

    for (int b : shown) {
        const bool req = ((requiredMask >> b) & 1) != 0;
        auto *t = new QLabel(QString::fromUtf8(ITEM_SHORT_NAMES[b]), tags);
        const QString bg     = req ? QStringLiteral("rgba(255,184,77,.16)")
                                   : QStringLiteral("rgba(85,216,255,.14)");
        const QString fg     = req ? QStringLiteral("#ffcf5a") : QStringLiteral("#9aeaff");
        const QString border = req ? QStringLiteral("rgba(255,184,77,.30)")
                                   : QStringLiteral("rgba(85,216,255,.30)");
        t->setStyleSheet(QStringLiteral(
            "QLabel{ padding:2px 8px; border-radius:5px;"
            " background:%1; color:%2; border:1px solid %3;"
            " font: 600 10px 'JetBrains Mono','Consolas',monospace; }"
        ).arg(bg).arg(fg).arg(border));
        tagLay->addWidget(t);
    }
    const int shownCount = static_cast<int>(shown.size());
    if (enabled > shownCount) {
        auto *more = new QLabel(QString("+%1").arg(enabled - shownCount), tags);
        more->setStyleSheet("color:#8ea6c7; font-size:10px; padding:0 4px;");
        tagLay->addWidget(more);
    }
    tagLay->addStretch();
    lay->addWidget(tags);

    auto *meta = new QLabel(QString("%1 项启用 / 必测 %2").arg(enabled).arg(required), wrap);
    meta->setStyleSheet("color:#8ea6c7; font-size:10px;");
    lay->addWidget(meta);
    return wrap;
}

static QWidget *buildStatusBadge(bool active, QWidget *parent)
{
    auto *wrap = new QWidget(parent);
    auto *lay = new QHBoxLayout(wrap);
    lay->setContentsMargins(6, 4, 6, 4);
    lay->setSpacing(0);
    lay->addStretch();
    auto *lbl = new QLabel(active ? QStringLiteral("启用") : QStringLiteral("禁用"), wrap);
    // 状态列较窄时，QTableWidget不会根据setCellWidget()中的标签内容自动扩列。
    // 为标签保留完整的双字显示宽度，避免在高DPI下被压缩成单个“启”字。
    lbl->setMinimumWidth(58);
    lbl->setAlignment(Qt::AlignCenter);
    const QString bg     = active ? QStringLiteral("rgba(103,247,177,.16)")
                                  : QStringLiteral("rgba(143,166,199,.14)");
    const QString fg     = active ? QStringLiteral("#67f7b1") : QStringLiteral("#8ea6c7");
    const QString border = active ? QStringLiteral("rgba(103,247,177,.30)")
                                  : QStringLiteral("rgba(143,166,199,.30)");
    lbl->setStyleSheet(QStringLiteral(
        "QLabel{ padding:3px 12px; border-radius:11px;"
        " background:%1; color:%2; border:1px solid %3;"
        " font: 600 11px 'PingFang SC','Microsoft YaHei',sans-serif; }"
    ).arg(bg).arg(fg).arg(border));
    lay->addWidget(lbl);
    lay->addStretch();
    return wrap;
}

// ───────────────────────────────────────────────────────────────────────────
// 主体
// ───────────────────────────────────────────────────────────────────────────
TemplateView::TemplateView(TemplateService *svc, QWidget *parent)
    : QWidget(parent), m_svc(svc)
{
    buildUi();
    if (m_svc)
        connect(m_svc, &TemplateService::templatesChanged, this, &TemplateView::reload);
    reload();
}

void TemplateView::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(16, 12, 16, 12);
    root->setSpacing(12);

    // ── 玻璃面板 ────────────────────────────────────────────────────
    auto *panel = new GlassPanel("型号列表", "全部 0 条 / 0 页", this);
    auto *body  = new QVBoxLayout(panel->body());
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(8);

    // ── 工具栏 ──────────────────────────────────────────────────────
    auto *bar = new QHBoxLayout();
    bar->setSpacing(8);

    m_searchEdit = new QLineEdit(panel->body());
    m_searchEdit->setPlaceholderText("搜索型号编码、名称或制造商（回车）");
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setMinimumHeight(32);

    m_voltageFilter = new QComboBox(panel->body());
    m_voltageFilter->addItem("全部电压", "");
    for (const auto &v : QStringList{"DC24V","DC48V","DC110V","DC220V","AC24V","AC110V","AC220V"})
        m_voltageFilter->addItem(v, v);

    m_pairFilter = new QComboBox(panel->body());
    m_pairFilter->addItem("全部触点", 0);
    m_pairFilter->addItem("1 对触点", 1);
    m_pairFilter->addItem("2 对触点", 2);
    m_pairFilter->addItem("3 对触点", 3);
    m_pairFilter->addItem("4 对触点", 4);

    m_btnAdd = new QPushButton("+ 新增类型", panel->body());
    m_btnAdd->setObjectName("SolidBtn");
    m_btnReload = new QPushButton("刷新", panel->body());

    bar->addWidget(m_searchEdit, 2);
    bar->addWidget(m_voltageFilter);
    bar->addWidget(m_pairFilter);
    bar->addWidget(m_btnAdd);
    bar->addWidget(m_btnReload);
    body->addLayout(bar);

    // ── 表格 ────────────────────────────────────────────────────────
    m_table = new QTableWidget(panel->body());
    const QStringList headers = {
        "序号", "型号编码 / 名称", "电压类型", "触点对数",
        "线圈参数", "测试项目", "状态", "操作"
    };
    m_table->setColumnCount(COL_COUNT);
    m_table->setHorizontalHeaderLabels(headers);
    m_table->verticalHeader()->setVisible(false);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setShowGrid(false);
    m_table->setFocusPolicy(Qt::NoFocus);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setDefaultSectionSize(64);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(COL_CODE,  QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(COL_ITEMS, QHeaderView::Stretch);
    // 状态和操作单元使用setCellWidget()绘制，表头无法从内部控件推导出可靠宽度。
    // 将这两列设为固定宽度，防止窗口缩放或高DPI环境下按钮和状态文字被挤压。
    m_table->horizontalHeader()->setSectionResizeMode(COL_STATUS, QHeaderView::Fixed);
    m_table->horizontalHeader()->setSectionResizeMode(COL_ACTION, QHeaderView::Fixed);
    m_table->setColumnWidth(COL_STATUS, 104);
    m_table->setColumnWidth(COL_ACTION, 116);
    m_table->horizontalHeader()->setStretchLastSection(false);
    m_table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    body->addWidget(m_table, 1);

    // ── 分页 ────────────────────────────────────────────────────────
    m_pager = new PaginationBar(panel->body());
    m_pager->setPageSize(15);
    body->addWidget(m_pager);

    root->addWidget(panel, 1);

    // ── 信号 ────────────────────────────────────────────────────────
    connect(m_btnAdd,    &QPushButton::clicked, this, &TemplateView::onAddClicked);
    connect(m_btnReload, &QPushButton::clicked, this, &TemplateView::reload);
    connect(m_searchEdit, &QLineEdit::returnPressed, this, &TemplateView::onSearchEdited);
    connect(m_searchEdit, &QLineEdit::textChanged, this, [this](const QString &t) {
        if (t.isEmpty()) onSearchEdited();
    });
    connect(m_voltageFilter, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &TemplateView::onFilterChanged);
    connect(m_pairFilter, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &TemplateView::onFilterChanged);
    connect(m_pager, &PaginationBar::pageChanged, this, &TemplateView::onPageChanged);
    connect(m_table, &QTableWidget::doubleClicked, this, [this](const QModelIndex &idx) {
        auto *it = m_table->item(idx.row(), COL_SEQ);
        if (it) onEditClicked(it->data(Qt::UserRole).toInt());
    });
}

void TemplateView::reload()
{
    if (!m_svc) return;

    const QString kw  = m_searchEdit->text().trimmed();
    const QString vt  = m_voltageFilter->currentData().toString();
    const int     cg  = m_pairFilter->currentData().toInt();

    int total = m_svc->totalCountFiltered(kw, vt, cg);
    m_pager->setTotalCount(total);

    const int page = m_pager->currentPage();
    auto items = m_svc->pageFiltered(kw, vt, cg, page, m_pager->pageSize(), this);

    m_table->setRowCount(items.size());
    for (int r = 0; r < items.size(); ++r) {
        auto *t = items[r];
        const bool active = t->recordStatus() == RecordStatus::Active;

        // ── 序号（携带 id 用于行级操作）
        const int seq = (m_pager->currentPage() - 1) * m_pager->pageSize() + r + 1;
        auto *seqIt = new QTableWidgetItem(QString::number(seq));
        seqIt->setTextAlignment(Qt::AlignCenter);
        seqIt->setData(Qt::UserRole, t->id());
        seqIt->setForeground(QColor("#8ea6c7"));
        m_table->setItem(r, COL_SEQ, seqIt);

        // ── 型号编码 / 名称（两行）
        auto *codeWrap = new QWidget();
        auto *cv = new QVBoxLayout(codeWrap);
        cv->setContentsMargins(8, 6, 8, 6); cv->setSpacing(2);
        auto *lblCode = new QLabel(t->code().isEmpty() ? "—" : t->code(), codeWrap);
        lblCode->setStyleSheet("color:#ebf3ff; font: 600 13px 'JetBrains Mono','Consolas',monospace;");
        cv->addWidget(lblCode);
        if (!t->modelName().isEmpty()) {
            auto *lblName = new QLabel(t->modelName(), codeWrap);
            lblName->setStyleSheet("color:#8ea6c7; font-size:11px;");
            lblName->setWordWrap(false);
            cv->addWidget(lblName);
        }
        m_table->setCellWidget(r, COL_CODE, codeWrap);

        // ── 电压徽标
        const QString vtxt = t->voltageType().isEmpty() ? "—" : t->voltageType();
        m_table->setCellWidget(r, COL_VOLTAGE, buildVoltageBadge(vtxt, m_table));

        // ── 触点点阵
        m_table->setCellWidget(r, COL_PAIRS, buildContactCell(t->contactGroups(), m_table));

        // ── 线圈参数
        auto *coilWrap = new QWidget();
        auto *clay = new QVBoxLayout(coilWrap);
        clay->setContentsMargins(8, 6, 8, 6); clay->setSpacing(2);
        auto *lblCoil = new QLabel(QString("%1 ~ %2 Ω")
            .arg(t->coilRMin(), 0, 'f', 1).arg(t->coilRMax(), 0, 'f', 1), coilWrap);
        lblCoil->setStyleSheet("color:#ebf3ff; font: 12px 'JetBrains Mono','Consolas',monospace;");
        clay->addWidget(lblCoil);
        if (!t->manufacturer().isEmpty()) {
            auto *lblM = new QLabel(t->manufacturer(), coilWrap);
            lblM->setStyleSheet("color:#8ea6c7; font-size:10px;");
            clay->addWidget(lblM);
        }
        m_table->setCellWidget(r, COL_COIL, coilWrap);

        // ── 测试项目
        m_table->setCellWidget(r, COL_ITEMS, buildItemsCell(t->enabledItems(), t->requiredItems(), m_table));

        // ── 状态
        m_table->setCellWidget(r, COL_STATUS, buildStatusBadge(active, m_table));

        // ── 操作（编辑 / 删除）
        const int tid = t->id();
        auto *actWrap = new QWidget();
        // 两个32像素操作按钮加间距和边距至少需要82像素；设置最小宽度后，
        // 即使外部样式或DPI变化也不会把按钮横向压扁或相互覆盖。
        actWrap->setMinimumWidth(96);
        auto *al = new QHBoxLayout(actWrap);
        al->setContentsMargins(4, 4, 4, 4); al->setSpacing(6);
        al->addStretch();
        auto makeBtn = [&](const QString &text, const QString &tip, const QString &color) {
            auto *b = new QToolButton(actWrap);
            b->setText(text);
            b->setToolTip(tip);
            b->setCursor(Qt::PointingHandCursor);
            b->setFixedSize(32, 32);
            b->setStyleSheet(QStringLiteral(
                "QToolButton{ border:1px solid rgba(143,166,199,.30); border-radius:6px;"
                " background:rgba(15,29,54,.45); color:%1; font-size:14px; }"
                "QToolButton:hover{ background:rgba(85,216,255,.10); border-color:rgba(85,216,255,.45); }"
            ).arg(color));
            return b;
        };
        auto *bEdit = makeBtn(QStringLiteral("✎"), QStringLiteral("编辑"), QStringLiteral("#9aeaff"));
        auto *bDel  = makeBtn(QStringLiteral("✕"), QStringLiteral("删除"), QStringLiteral("#ff8aa3"));
        connect(bEdit, &QToolButton::clicked, this, [this, tid] { onEditClicked(tid); });
        connect(bDel,  &QToolButton::clicked, this, [this, tid] { onDeleteClicked(tid); });
        al->addWidget(bEdit);
        al->addWidget(bDel);
        al->addStretch();
        m_table->setCellWidget(r, COL_ACTION, actWrap);

        // 禁用行整体半透明
        if (!active) {
            for (int c = 0; c < COL_COUNT; ++c)
                if (auto *w = m_table->cellWidget(r, c)) w->setStyleSheet(
                    w->styleSheet() + "QWidget{opacity:.55;}");
            seqIt->setForeground(QColor("#6b7ba4"));
        }
    }
    qDeleteAll(items);

    if (auto *gp = qobject_cast<GlassPanel*>(m_table->parentWidget()->parentWidget())) {
        gp->setSubtitle(QString("全部 %1 条 / %2 页").arg(total).arg(m_pager->totalPages()));
    }
}

// ── 行操作 ────────────────────────────────────────────────────────────────
void TemplateView::onAddClicked()
{
    TemplateEditDialog dlg(nullptr, m_svc, this);
    if (dlg.exec() != QDialog::Accepted) return;
    RelayTemplate t;
    dlg.fillTo(&t);
    if (!m_svc->addTemplate(&t)) {
        QMessageBox::warning(this, "新建失败", "无法写入数据库，请检查日志。");
        return;
    }
    // 主表写入成功后，回写子表与关联案例
    dlg.persistChildren(m_svc, t.id());
}

void TemplateView::onEditClicked(int templateId)
{
    if (templateId < 0) return;
    auto *cur = m_svc->getTemplate(templateId, this);
    if (!cur) {
        QMessageBox::warning(this, "加载失败", "无法读取该型号。");
        return;
    }
    TemplateEditDialog dlg(cur, m_svc, this);
    if (dlg.exec() == QDialog::Accepted) {
        dlg.fillTo(cur);
        if (m_svc->updateTemplate(cur))
            dlg.persistChildren(m_svc, cur->id());
    }
    cur->deleteLater();
}

void TemplateView::onDeleteClicked(int templateId)
{
    if (templateId < 0) return;
    auto ans = QMessageBox::question(this, "删除确认",
        QString("确定删除型号 ID=%1 吗？关联的指标行与案例绑定将一并删除，操作不可撤销。")
            .arg(templateId));
    if (ans != QMessageBox::Yes) return;
    QString errorText;
    if (!m_svc->deleteTemplate(templateId, &errorText)) {
        QMessageBox::warning(this, "无法删除",
                             errorText.isEmpty() ? QStringLiteral("删除失败")
                                                 : errorText);
    }
}

void TemplateView::onSearchEdited()
{
    m_pager->goToPage(1);
    reload();
}

void TemplateView::onFilterChanged()
{
    m_pager->goToPage(1);
    reload();
}

void TemplateView::onPageChanged(int)
{
    reload();
}
