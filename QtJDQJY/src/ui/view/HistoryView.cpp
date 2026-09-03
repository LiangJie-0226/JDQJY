/**
 * @file HistoryView.cpp
 * @brief 校验报告列表实现。
 */
#include "HistoryView.h"

#include "service/HistoryService.h"
#include "service/RelayTestProfileService.h"
#include "service/ReportService.h"
#include "service/TaskMetricService.h"
#include "ui/view/TaskMetricDialog.h"
#include "ui/widget/GlassPanel.h"
#include "ui/widget/PaginationBar.h"
#include "util/ThemeManager.h"
#include "util/WindowChrome.h"

#include <QComboBox>
#include <QDateTimeEdit>
#include <QEvent>
#include <QFileDialog>
#include <QFrame>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
enum ReportColumn {
    SequenceColumn = 0, ReportNoColumn, ModelColumn, TestCaseColumn, DutColumn,
    CycleColumn, StartedColumn, FinishedColumn, OperationColumn, ReportColumnCount
};

QTableWidgetItem *readOnlyItem(const QString &text)
{
    auto *item = new QTableWidgetItem(text.isEmpty() ? QStringLiteral("—") : text);
    item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    item->setToolTip(item->text());
    return item;
}

HistoryQuery makeQuery(QLineEdit *reportNo, QComboBox *model, QLineEdit *batchNo,
                       QDateTimeEdit *from, QDateTimeEdit *to, int page, int pageSize)
{
    HistoryQuery query;
    query.reportNo = reportNo->text().trimmed();
    query.modelKeyword = model->currentData().toString();
    query.dutLot = batchNo->text().trimmed();
    query.from = from->dateTime();
    query.to = to->dateTime();
    query.page = page;
    query.pageSize = pageSize;
    return query;
}
} // namespace

HistoryView::HistoryView(HistoryService *historyService,
                         ReportService *reportService,
                         RelayTestProfileService *profileService,
                         TaskMetricService *metricService,
                         QWidget *parent)
    : QWidget(parent)
    , m_historyService(historyService)
    , m_reportService(reportService)
    , m_profileService(profileService)
    , m_metricService(metricService)
{
    buildUi();
    reloadModelOptions();
    reload();
}

void HistoryView::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    auto *scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("ReportPageScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    auto *page = new QWidget(scroll);
    page->setObjectName(QStringLiteral("ReportPage"));
    /* 保持原型控件尺寸；窗口不足时使用最外层滚动，不压缩筛选区和表格。 */
    page->setMinimumWidth(1160);
    auto *pageLayout = new QVBoxLayout(page);
    pageLayout->setContentsMargins(16, 12, 16, 12);
    pageLayout->setSpacing(12);
    auto *panel = new GlassPanel(QStringLiteral("校验报告"),
                                 QStringLiteral("按子任务查询、查看并导出固定编号报告"), page);
    auto *body = new QVBoxLayout(panel->body());
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(12);

    auto *filters = new QHBoxLayout();
    filters->setSpacing(10);
    const auto field = [panel](const QString &title, QWidget *editor, int width) {
        auto *box = new QWidget(panel->body());
        auto *layout = new QVBoxLayout(box);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(4);
        auto *label = new QLabel(title, box);
        label->setObjectName(QStringLiteral("FilterLabel"));
        editor->setParent(box);
        editor->setFixedWidth(width);
        editor->setFixedHeight(40);
        box->setFixedWidth(width);
        box->setMinimumHeight(62);
        layout->addWidget(label);
        layout->addWidget(editor);
        return box;
    };
    m_reportNo = new QLineEdit();
    m_reportNo->setPlaceholderText(QStringLiteral("RPT-yyyyMMdd-..."));
    m_model = new QComboBox();
    m_batchNo = new QLineEdit();
    m_batchNo->setPlaceholderText(QStringLiteral("批次号"));

    auto *range = new QFrame(panel->body());
    range->setObjectName(QStringLiteral("ReportTimeRange"));
    range->setFixedWidth(380);
    range->setFixedHeight(40);
    auto *rangeLayout = new QHBoxLayout(range);
    rangeLayout->setContentsMargins(8, 0, 8, 0);
    rangeLayout->setSpacing(8);
    m_from = new QDateTimeEdit(range);
    m_to = new QDateTimeEdit(range);
    for (QDateTimeEdit *edit : {m_from, m_to}) {
        edit->setCalendarPopup(true);
        edit->setDisplayFormat(QStringLiteral("yyyy-MM-dd HH:mm"));
        edit->setFrame(false);
        edit->setFixedWidth(158);
    }
    m_from->setDateTime(QDateTime::currentDateTime().addDays(-30));
    m_to->setDateTime(QDateTime::currentDateTime());
    auto *separator = new QLabel(QStringLiteral("至"), range);
    separator->setObjectName(QStringLiteral("MutedText"));
    rangeLayout->addWidget(m_from, 1);
    rangeLayout->addWidget(separator);
    rangeLayout->addWidget(m_to, 1);

    filters->addWidget(field(QStringLiteral("报告编号"), m_reportNo, 150));
    filters->addWidget(field(QStringLiteral("型号"), m_model, 170));
    filters->addWidget(field(QStringLiteral("批次号"), m_batchNo, 130));
    filters->addWidget(field(QStringLiteral("开始时间范围"), range, 380));
    filters->addStretch(1);
    m_searchButton = new QPushButton(QStringLiteral("查询"), panel->body());
    m_searchButton->setObjectName(QStringLiteral("SolidBtn"));
    m_resetButton = new QPushButton(QStringLiteral("重置"), panel->body());
    m_searchButton->setFixedSize(100, 40);
    m_resetButton->setFixedSize(100, 40);
    filters->addWidget(m_searchButton, 0, Qt::AlignBottom);
    filters->addWidget(m_resetButton, 0, Qt::AlignBottom);
    body->addLayout(filters);

    m_table = new QTableWidget(panel->body());
    m_table->setObjectName(QStringLiteral("ReportTable"));
    m_table->setColumnCount(ReportColumnCount);
    m_table->setHorizontalHeaderLabels({QStringLiteral("序号"), QStringLiteral("报告编号"),
        QStringLiteral("型号"), QStringLiteral("测试案例"), QStringLiteral("DUT 序列号"),
        QStringLiteral("轮次"), QStringLiteral("开始时间"), QStringLiteral("结束时间"),
        QStringLiteral("操作")});
    m_table->verticalHeader()->setVisible(false);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setShowGrid(false);
    m_table->setFocusPolicy(Qt::NoFocus);
    m_table->setWordWrap(false);
    m_table->verticalHeader()->setDefaultSectionSize(56);
    m_table->verticalHeader()->setMinimumSectionSize(56);
    m_table->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    m_table->setMinimumWidth(0);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    m_table->viewport()->installEventFilter(this);
    updateColumnWidths();
    body->addWidget(m_table, 1);

    m_pager = new PaginationBar(panel->body());
    m_pager->setPageSize(15);
    body->addWidget(m_pager);
    pageLayout->addWidget(panel, 1);
    scroll->setWidget(page);
    root->addWidget(scroll, 1);
    connect(m_searchButton, &QPushButton::clicked, this, &HistoryView::onSearchClicked);
    connect(m_resetButton, &QPushButton::clicked, this, &HistoryView::onResetClicked);
    connect(m_pager, &PaginationBar::pageChanged, this, &HistoryView::onPageChanged);
    connect(m_table, &QTableWidget::cellClicked, this, [this](int row, int column) {
        if (column != OperationColumn)
            openDetail(subTaskIdAt(row));
    });
}

void HistoryView::reloadModelOptions()
{
    const QString previous = m_model->currentData().toString();
    m_model->clear();
    m_model->addItem(QStringLiteral("全部型号"), QString());
    QString error;
    const QList<RelayModelOption> catalog = m_profileService
        ? m_profileService->catalog(&error) : QList<RelayModelOption>{};
    for (const RelayModelOption &option : catalog)
        m_model->addItem(QStringLiteral("%1 · %2").arg(option.code, option.modelName), option.code);
    const int index = m_model->findData(previous);
    if (index >= 0)
        m_model->setCurrentIndex(index);
}

void HistoryView::reload()
{
    if (!m_historyService)
        return;
    HistoryQuery query = makeQuery(m_reportNo, m_model, m_batchNo, m_from, m_to,
                                   m_pager->currentPage(), m_pager->pageSize());
    m_pager->setTotalCount(m_historyService->totalCount(query));
    query.page = m_pager->currentPage();
    const QList<HistoryRecord> records = m_historyService->search(query);
    m_table->setRowCount(records.size());
    for (int row = 0; row < records.size(); ++row) {
        m_table->setRowHeight(row, 56);
        const HistoryRecord &record = records.at(row);
        auto *sequence = readOnlyItem(QString::number((query.page - 1) * query.pageSize + row + 1));
        sequence->setData(Qt::UserRole, record.subTaskId);
        m_table->setItem(row, SequenceColumn, sequence);
        m_table->setItem(row, ReportNoColumn, readOnlyItem(record.reportNo));
        const QString model = record.modelCodeSnapshot.isEmpty()
            ? (record.modelCode.isEmpty() ? record.modelName : record.modelCode)
            : record.modelCodeSnapshot;
        m_table->setItem(row, ModelColumn, readOnlyItem(model));
        const QString caseName = record.testCaseNameSnapshot.isEmpty()
            ? record.testCaseName : record.testCaseNameSnapshot;
        const QString caseVersion = record.testCaseVersionSnapshot.isEmpty()
            ? record.testCaseVersion : record.testCaseVersionSnapshot;
        m_table->setItem(row, TestCaseColumn,
            readOnlyItem(caseName.isEmpty() ? QString() : QStringLiteral("%1 v%2").arg(caseName, caseVersion)));
        m_table->setItem(row, DutColumn, readOnlyItem(record.relaySn));
        m_table->setItem(row, CycleColumn,
            readOnlyItem(QStringLiteral("%1/%2").arg(record.completedCycleCount).arg(record.plannedCycleCount)));
        m_table->setItem(row, StartedColumn, readOnlyItem(record.startedAt.isValid()
            ? record.startedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) : QString()));
        m_table->setItem(row, FinishedColumn, readOnlyItem(record.finishedAt.isValid()
            ? record.finishedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) : QString()));

        auto *operations = new QWidget(m_table);
        operations->setObjectName(QStringLiteral("TableActionCell"));
        auto *operationLayout = new QHBoxLayout(operations);
        operationLayout->setContentsMargins(6, 5, 6, 5);
        operationLayout->setSpacing(7);
        operationLayout->setAlignment(Qt::AlignCenter);
        const auto makeActionButton = [operations](const QString &iconPath,
                                                   const QString &text) {
            auto *button = new QToolButton(operations);
            button->setObjectName(QStringLiteral("ReportActionButton"));
            button->setFixedSize(30, 30);
            button->setIconSize(QSize(16, 16));
            button->setIcon(QIcon(iconPath));
            button->setToolTip(text);
            button->setAccessibleName(text);
            return button;
        };
        QToolButton *viewButton = makeActionButton(QStringLiteral(":/icons/action-view.svg"),
                                                   QStringLiteral("查看详情"));
        QToolButton *exportButton = makeActionButton(QStringLiteral(":/icons/action-export.svg"),
                                                     QStringLiteral("导出报告"));
        QToolButton *deleteButton = makeActionButton(QStringLiteral(":/icons/action-delete.svg"),
                                                     QStringLiteral("删除任务"));
        operationLayout->addWidget(viewButton);
        operationLayout->addWidget(exportButton);
        operationLayout->addWidget(deleteButton);
        connect(viewButton, &QToolButton::clicked, this,
                [this, id = record.subTaskId]() { openDetail(id); });
        connect(exportButton, &QToolButton::clicked, this,
                [this, id = record.subTaskId]() { exportReport(id); });
        connect(deleteButton, &QToolButton::clicked, this,
                [this, id = record.subTaskId]() { deleteRecord(id); });
        m_table->setCellWidget(row, OperationColumn, operations);
    }
}

void HistoryView::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateColumnWidths();
}

bool HistoryView::eventFilter(QObject *watched, QEvent *event)
{
    if (m_table != nullptr && watched == m_table->viewport()
        && event->type() == QEvent::Resize && !m_columnResizePending) {
        m_columnResizePending = true;
        QTimer::singleShot(0, this, [this]() {
            m_columnResizePending = false;
            updateColumnWidths();
        });
    }
    return QWidget::eventFilter(watched, event);
}

void HistoryView::updateColumnWidths()
{
    if (m_table == nullptr)
        return;
    const int width = qMax(980, m_table->viewport()->width());
    constexpr int sequenceWidth = 52;
    constexpr int cycleWidth = 64;
    constexpr int operationWidth = 130;
    const int flexible = qMax(720, width - sequenceWidth - cycleWidth - operationWidth);
    m_table->setColumnWidth(SequenceColumn, sequenceWidth);
    const int reportWidth = flexible * 18 / 100;
    const int modelWidth = flexible * 13 / 100;
    const int dutWidth = flexible * 12 / 100;
    const int startedWidth = flexible * 17 / 100;
    const int finishedWidth = flexible * 17 / 100;
    const int caseWidth = flexible - reportWidth - modelWidth - dutWidth
                          - startedWidth - finishedWidth;
    m_table->setColumnWidth(ReportNoColumn, reportWidth);
    m_table->setColumnWidth(ModelColumn, modelWidth);
    m_table->setColumnWidth(TestCaseColumn, caseWidth);
    m_table->setColumnWidth(DutColumn, dutWidth);
    m_table->setColumnWidth(CycleColumn, cycleWidth);
    m_table->setColumnWidth(StartedColumn, startedWidth);
    m_table->setColumnWidth(FinishedColumn, finishedWidth);
    m_table->setColumnWidth(OperationColumn, operationWidth);
}

QString HistoryView::subTaskIdAt(int row) const
{
    QTableWidgetItem *item = m_table->item(row, SequenceColumn);
    return item ? item->data(Qt::UserRole).toString() : QString();
}

void HistoryView::openDetail(const QString &subTaskId)
{
    if (subTaskId.isEmpty() || !m_metricService)
        return;
    if (TaskMetricDialog *existing = m_detailDialogs.value(subTaskId)) {
        existing->raise();
        existing->activateWindow();
        return;
    }
    auto *dialog = new TaskMetricDialog(m_metricService, subTaskId, false, this);
    m_detailDialogs.insert(subTaskId, dialog);
    connect(dialog, &QObject::destroyed, this, [this, subTaskId]() {
        m_detailDialogs.remove(subTaskId);
    });
    dialog->show();
}

void HistoryView::exportReport(const QString &subTaskId)
{
    if (!m_reportService || subTaskId.isEmpty())
        return;
    HistoryRecord record;
    if (!m_historyService->recordById(subTaskId, &record))
        return;
    const QString fileName = QStringLiteral("%1.pdf").arg(
        record.reportNo.isEmpty() ? QStringLiteral("relay-report") : record.reportNo);
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("导出报告"),
                                                      fileName, QStringLiteral("PDF (*.pdf)"));
    if (path.isEmpty())
        return;
    if (m_reportService->exportPdf(subTaskId, path))
        QMessageBox::information(this, QStringLiteral("导出成功"),
                                 QStringLiteral("报告已保存到\n%1").arg(path));
    else
        QMessageBox::warning(this, QStringLiteral("导出失败"), QStringLiteral("PDF报告生成失败。"));
}

void HistoryView::deleteRecord(const QString &subTaskId)
{
    if (!m_historyService || subTaskId.isEmpty())
        return;
    HistoryRecord record;
    if (!m_historyService->recordById(subTaskId, &record)) {
        QMessageBox::warning(this, QStringLiteral("删除失败"),
                             QStringLiteral("历史记录不存在或已被删除。"));
        return;
    }
    const QString identity = record.reportNo.isEmpty()
        ? record.taskNo : record.reportNo;
    const QMessageBox::StandardButton choice = QMessageBox::question(
        this,
        QStringLiteral("删除任务"),
        QStringLiteral("确定删除记录 %1 吗？\n\n"
                       "将级联删除该试验的全部测量记录与判定规则快照，"
                       "操作不可恢复。")
            .arg(identity),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (choice != QMessageBox::Yes)
        return;
    QString errorText;
    if (!m_historyService->deleteRecord(subTaskId, &errorText)) {
        QMessageBox::warning(this, QStringLiteral("删除失败"),
                             errorText.isEmpty()
                                 ? QStringLiteral("数据库删除失败。")
                                 : errorText);
        return;
    }
    /* 删除后关闭该记录仍打开的详情弹窗，避免弹窗继续查询已删除数据。 */
    if (TaskMetricDialog *detail = m_detailDialogs.value(subTaskId))
        detail->deleteLater();
    reload();
}

void HistoryView::onSearchClicked()
{
    m_pager->goToPage(1);
    reload();
}

void HistoryView::onResetClicked()
{
    m_reportNo->clear();
    m_model->setCurrentIndex(0);
    m_batchNo->clear();
    m_from->setDateTime(QDateTime::currentDateTime().addDays(-30));
    m_to->setDateTime(QDateTime::currentDateTime());
    m_pager->goToPage(1);
    reload();
}

void HistoryView::onPageChanged(int)
{
    reload();
}
