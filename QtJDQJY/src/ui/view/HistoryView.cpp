/**
 * @file HistoryView.cpp
 * @brief HistoryView 实现：玻璃面板 + 筛选 + 分页表 + 详情。
 */
#include "HistoryView.h"
#include "SubTaskDetailDialog.h"
#include "service/HistoryService.h"
#include "service/ReportService.h"
#include "ui/widget/GlassPanel.h"
#include "ui/widget/PaginationBar.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QLineEdit>
#include <QDateTimeEdit>
#include <QComboBox>
#include <QPushButton>
#include <QTableWidget>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QFileDialog>

/**
 * @brief 构造函数：保存服务指针、构建 UI 并加载首屏数据。
 * @param hist 历史会话查询服务
 * @param rep  报告导出服务
 * @param parent 父窗口指针
 */
HistoryView::HistoryView(HistoryService *hist, ReportService *rep, QWidget *parent)
    : QWidget(parent), m_hist(hist), m_rep(rep)
{
    buildUi();
    reload();
}

/**
 * @brief 把筛选区当前输入收集为 HistoryQuery。
 * @param sn DUT 序列号输入框
 * @param lot 批次号输入框
 * @param from 起始时间
 * @param to 结束时间
 * @param result 结果筛选下拉框（userData 为实际值）
 * @param page 页码（从 1 开始）
 * @param size 每页条数
 * @return 组装好的查询条件
 */
static HistoryQuery makeQuery(QLineEdit *sn, QLineEdit *lot,
                              QLineEdit *reportNo, QLineEdit *model,
                              QLineEdit *testCase, QDateTimeEdit *from,
                              QDateTimeEdit *to, QComboBox *result, int page, int size)
{
    HistoryQuery q;
    q.dutSn  = sn->text().trimmed();
    q.dutLot = lot->text().trimmed();
    q.reportNo = reportNo->text().trimmed();
    q.modelKeyword = model->text().trimmed();
    q.testCaseKeyword = testCase->text().trimmed();
    q.from   = from->dateTime();
    q.to     = to->dateTime();
    q.result = result->currentData().toString();
    q.page = page;
    q.pageSize = size;
    return q;
}

/**
 * @brief 构建视图 UI：GlassPanel 卡片内依次放筛选条、表格、分页栏，并连接信号。
 */
void HistoryView::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(16, 12, 16, 12);
    root->setSpacing(12);

    auto *panel = new GlassPanel("会话列表", "", this);
    auto *body = new QVBoxLayout(panel->body());
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(8);

    // ===== 筛选条：两行网格 + 按钮行 =====
    auto *grid = new QGridLayout();
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(8);
    auto mkLabel = [&](const QString &t) {
        auto *l = new QLabel(t, panel->body());
        l->setStyleSheet("color:#8ea6c7; font-size:11px;");
        return l;
    };
    m_dutSn  = new QLineEdit(panel->body());
    m_dutSn->setPlaceholderText("如 DUT-AUTO");
    m_dutLot = new QLineEdit(panel->body());
    m_dutLot->setPlaceholderText("如 LOT-20260426");
    m_reportNo = new QLineEdit(panel->body());
    m_reportNo->setPlaceholderText(QStringLiteral("RPT-20260828-..."));
    m_model = new QLineEdit(panel->body());
    m_model->setPlaceholderText(QStringLiteral("型号编码或名称"));
    m_testCase = new QLineEdit(panel->body());
    m_testCase->setPlaceholderText(QStringLiteral("案例名称或版本"));
    m_from   = new QDateTimeEdit(panel->body());
    m_from->setCalendarPopup(true);
    m_from->setDateTime(QDateTime::currentDateTime().addDays(-30));
    m_to     = new QDateTimeEdit(panel->body());
    m_to->setCalendarPopup(true);
    m_to->setDateTime(QDateTime::currentDateTime());
    m_result = new QComboBox(panel->body());
    m_result->addItem("全部", QString());
    m_result->addItem("PASS", QString("PASS"));
    m_result->addItem("FAIL", QString("FAIL"));
    m_result->addItem("ABORTED", QString("ABORTED"));
    m_result->addItem("PENDING", QString("PENDING"));

    m_btnSearch = new QPushButton("查询", panel->body());
    m_btnSearch->setObjectName("SolidBtn");
    m_btnReset  = new QPushButton("重置", panel->body());
    m_btnDetail = new QPushButton("查看详情", panel->body());
    m_btnExport = new QPushButton("导出选中 (PDF)", panel->body());
    m_btnExport->setObjectName("SuccessBtn");

    grid->addWidget(mkLabel("报告编号"),   0, 0); grid->addWidget(m_reportNo, 0, 1);
    grid->addWidget(mkLabel("型号"),       0, 2); grid->addWidget(m_model, 0, 3);
    grid->addWidget(mkLabel("测试案例"),   0, 4); grid->addWidget(m_testCase, 0, 5);
    grid->addWidget(mkLabel("DUT 序列号"), 1, 0); grid->addWidget(m_dutSn,  1, 1);
    grid->addWidget(mkLabel("批次号"),     1, 2); grid->addWidget(m_dutLot, 1, 3);
    grid->addWidget(mkLabel("结果"),       1, 4); grid->addWidget(m_result, 1, 5);
    grid->addWidget(mkLabel("起始时间"),   2, 0); grid->addWidget(m_from,   2, 1);
    grid->addWidget(mkLabel("结束时间"),   2, 2); grid->addWidget(m_to,     2, 3);
    auto *btnRow = new QHBoxLayout();
    btnRow->addWidget(m_btnSearch);
    btnRow->addWidget(m_btnReset);
    btnRow->addStretch();
    btnRow->addWidget(m_btnDetail);
    btnRow->addWidget(m_btnExport);
    grid->addLayout(btnRow, 2, 4, 1, 2);
    body->addLayout(grid);

    // ===== 会话表格 =====
    m_table = new QTableWidget(panel->body());
    QStringList headers = {"报告编号", "任务号", "型号", "测试案例", "DUT 序列号",
                           "轮次", "结束时间", "判定", "槽位"};
    m_table->setColumnCount(headers.size());
    m_table->setHorizontalHeaderLabels(headers);
    m_table->verticalHeader()->setVisible(false);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setShowGrid(false);
    m_table->setFocusPolicy(Qt::NoFocus);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setStretchLastSection(true);
    body->addWidget(m_table, 1);

    // ===== 底部分页栏 =====
    m_pager = new PaginationBar(panel->body());
    m_pager->setPageSize(15);
    body->addWidget(m_pager);

    root->addWidget(panel, 1);

    connect(m_btnSearch, &QPushButton::clicked, this, &HistoryView::onSearchClicked);
    connect(m_btnReset,  &QPushButton::clicked, this, &HistoryView::onResetClicked);
    connect(m_btnDetail, &QPushButton::clicked, this, &HistoryView::onDetailClicked);
    connect(m_btnExport, &QPushButton::clicked, this, &HistoryView::onExportSelectedClicked);
    connect(m_pager,     &PaginationBar::pageChanged, this, &HistoryView::onPageChanged);
    connect(m_table,     &QTableWidget::doubleClicked, this, [this](const QModelIndex &) { onDetailClicked(); });
}

/**
 * @brief 按当前筛选条件重新查询，刷新分页栏与表格内容（PASS/FAIL 判定列着色）。
 */
void HistoryView::reload()
{
    if (!m_hist) return;
    auto q = makeQuery(m_dutSn, m_dutLot, m_reportNo, m_model, m_testCase,
                       m_from, m_to, m_result,
                       m_pager->currentPage(), m_pager->pageSize());
    int total = m_hist->totalCount(q);
    m_pager->setTotalCount(total);
    q.page = m_pager->currentPage();
    const QList<HistoryRecord> records = m_hist->search(q);

    m_table->setRowCount(records.size());
    for (int r = 0; r < records.size(); ++r) {
        const HistoryRecord &record = records.at(r);
        auto put = [&](int c, const QString &txt, bool storeId = false) {
            auto *it = new QTableWidgetItem(txt);
            if (storeId) it->setData(Qt::UserRole, record.subTaskId);
            m_table->setItem(r, c, it);
        };
        put(0, record.reportNo, true);
        put(1, record.taskNo);
        put(2, record.modelCode.isEmpty() ? record.modelName : record.modelCode);
        put(3, record.testCaseName.isEmpty()
                   ? QStringLiteral("—")
                   : QStringLiteral("%1 v%2").arg(record.testCaseName,
                                                   record.testCaseVersion));
        put(4, record.relaySn);
        put(5, QStringLiteral("%1/%2")
                   .arg(record.completedCycleCount)
                   .arg(record.plannedCycleCount));
        put(6, record.finishedAt.isValid()
                   ? record.finishedAt.toString("yyyy-MM-dd hh:mm:ss")
                   : "—");
        put(7, record.result.isEmpty() ? "—" : record.result);
        if (auto *it5 = m_table->item(r, 7)) {
            if (record.result == "PASS") it5->setForeground(QColor("#67f7b1"));
            else if (record.result == "FAIL" || record.result == "ABORTED")
                it5->setForeground(QColor("#ff5378"));
        }
        put(8, record.slot >= 0
                   ? QStringLiteral("工位#%1").arg(record.slot + 1)
                   : "—");
    }
}

/**
 * @brief 取当前选中行的子任务 UUID（存于第 0 列 Qt::UserRole）。
 * @return 子任务 UUID；未选中时返回空字符串
 */
QString HistoryView::selectedSubTaskId() const
{
    auto sel = m_table->selectionModel()->selectedRows();
    if (sel.isEmpty()) return QString();
    auto *it = m_table->item(sel.first().row(), 0);
    return it ? it->data(Qt::UserRole).toString() : QString();
}

/// 「查询」槽：回到第 1 页并重新加载。
void HistoryView::onSearchClicked()
{
    m_pager->goToPage(1);
    reload();
}

/// 「重置」槽：恢复默认筛选条件（近 30 天 / 全部结果）并重新加载。
void HistoryView::onResetClicked()
{
    m_dutSn->clear();
    m_dutLot->clear();
    m_reportNo->clear();
    m_model->clear();
    m_testCase->clear();
    m_from->setDateTime(QDateTime::currentDateTime().addDays(-30));
    m_to->setDateTime(QDateTime::currentDateTime());
    m_result->setCurrentIndex(0);
    m_pager->goToPage(1);
    reload();
}

/// 「查看详情」槽：校验选中行后加载历史记录并弹出 SubTaskDetailDialog。
void HistoryView::onDetailClicked()
{
    const QString subTaskId = selectedSubTaskId();
    if (subTaskId.isEmpty()) {
        QMessageBox::information(this, "请选择", "请先选中一行历史记录。");
        return;
    }
    HistoryRecord record;
    if (!m_hist->recordById(subTaskId, &record)) {
        QMessageBox::warning(this, "未找到", "无法读取该会话。");
        return;
    }
    SubTaskDetailDialog dlg(record, m_rep, this);
    dlg.exec();
}

/// 「导出选中」槽：弹保存对话框，将选中会话经 ReportService 导出为 PDF。
void HistoryView::onExportSelectedClicked()
{
    const QString subTaskId = selectedSubTaskId();
    if (subTaskId.isEmpty()) {
        QMessageBox::information(this, "请选择", "请先选中一行历史记录。");
        return;
    }
    HistoryRecord record;
    if (!m_hist->recordById(subTaskId, &record))
        return;
    const QString dut = record.relaySn.isEmpty()
        ? QStringLiteral("DUT") : record.relaySn;
    QString def = QStringLiteral("%1_%2.pdf")
                      .arg(record.reportNo, dut);
    QString path = QFileDialog::getSaveFileName(this, "导出 PDF", def, "PDF (*.pdf)");
    if (!path.isEmpty()) {
        bool ok = m_rep->exportPdf(subTaskId, path);
        if (ok) QMessageBox::information(this, "导出成功", "已保存到\n" + path);
        else    QMessageBox::warning(this, "导出失败", "PDF 渲染失败。");
    }
}

/// 翻页槽：分页栏页码变化后重新加载当前页。
void HistoryView::onPageChanged(int) { reload(); }

void HistoryView::reloadAndOpenReport(const QString &subTaskId)
{
    reload();
    if (subTaskId.isEmpty())
        return;
    HistoryRecord record;
    if (!m_hist || !m_hist->recordById(subTaskId, &record)) {
        QMessageBox::warning(this, QStringLiteral("报告不可用"),
                             QStringLiteral("无法读取对应的子任务报告。"));
        return;
    }
    SubTaskDetailDialog dialog(record, m_rep, this);
    dialog.exec();
}
