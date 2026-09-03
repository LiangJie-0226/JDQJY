/**
 * @file TestCaseView.cpp
 * @brief TestCaseView 实现：标题行 + 玻璃面板 + 工具栏 + 分页表格 + XML 上传下载。
 *
 * 作者：LiangJie
 * 创建时间：2026-04-29
 * 修改时间：2026-04-29
 */
#include "TestCaseView.h"
#include "TestCaseEditDialog.h"
#include "service/TestCaseService.h"
#include "service/TestCaseXmlCodec.h"
#include "model/TestCase.h"
#include "ui/widget/GlassPanel.h"
#include "ui/widget/PaginationBar.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QComboBox>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QMessageBox>
#include <QLabel>
#include <QFileDialog>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <QDialog>
#include <QDialogButtonBox>

// 表格列索引
enum ColIndex {
    COL_SEQ = 0, COL_NAME, COL_VERSION, COL_DESC,
    COL_SCOPE, COL_LINKED_MODELS, COL_CREATED, COL_STATUS, COL_XML, COL_COUNT
};

TestCaseView::TestCaseView(TestCaseService *svc, QWidget *parent)
    : QWidget(parent), m_svc(svc)
{
    buildUi();
    if (m_svc)
        connect(m_svc, &TestCaseService::testCasesChanged, this, &TestCaseView::reload);
    reload();
}

void TestCaseView::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(16, 12, 16, 12);
    root->setSpacing(12);

    // ===== 玻璃面板 =====
    auto *panel = new GlassPanel(QStringLiteral("案例列表"), QStringLiteral("全部 0 条 / 0 页"), this);
    auto *body = new QVBoxLayout(panel->body());
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(8);

    // 工具栏：搜索 + 状态筛选 + 操作按钮
    auto *bar = new QHBoxLayout();
    bar->setSpacing(8);

    m_searchEdit = new QLineEdit(panel->body());
    m_searchEdit->setPlaceholderText(QStringLiteral("搜索案例名称、描述或适用范围（回车）"));
    m_searchEdit->setClearButtonEnabled(true);

    m_statusFilter = new QComboBox(panel->body());
    m_statusFilter->addItem(QStringLiteral("全部状态"), -1);
    m_statusFilter->addItem(QStringLiteral("启用"), 1);
    m_statusFilter->addItem(QStringLiteral("禁用"), 0);

    m_btnDownloadTpl = new QPushButton(QStringLiteral("下载模板"), panel->body());
    m_btnDownloadTpl->setObjectName(QStringLiteral("GhostBtn"));
    m_btnAdd = new QPushButton(QStringLiteral("+ 新增案例"), panel->body());
    m_btnAdd->setObjectName(QStringLiteral("SolidBtn"));
    m_btnView = new QPushButton(QStringLiteral("查看"), panel->body());
    m_btnEdit = new QPushButton(QStringLiteral("编辑"), panel->body());
    m_btnDelete = new QPushButton(QStringLiteral("删除"), panel->body());
    m_btnDelete->setObjectName(QStringLiteral("DangerBtn"));
    m_btnReload = new QPushButton(QStringLiteral("刷新"), panel->body());

    bar->addWidget(m_searchEdit, 2);
    bar->addWidget(m_statusFilter);
    bar->addWidget(m_btnDownloadTpl);
    bar->addWidget(m_btnAdd);
    bar->addWidget(m_btnView);
    bar->addWidget(m_btnEdit);
    bar->addWidget(m_btnDelete);
    bar->addWidget(m_btnReload);
    body->addLayout(bar);

    // 表格
    m_table = new QTableWidget(panel->body());
    const QStringList headers = {
        QStringLiteral("序号"), QStringLiteral("案例名称"), QStringLiteral("版本"),
        QStringLiteral("描述"), QStringLiteral("适用范围"),
        QStringLiteral("关联型号"),
        QStringLiteral("创建时间"), QStringLiteral("状态"), QStringLiteral("XML 文件")
    };
    m_table->setColumnCount(COL_COUNT);
    m_table->setHorizontalHeaderLabels(headers);
    m_table->verticalHeader()->setVisible(false);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setShowGrid(false);
    m_table->setFocusPolicy(Qt::NoFocus);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(COL_NAME, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(COL_DESC, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(COL_XML, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(COL_STATUS, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setStretchLastSection(false);
    body->addWidget(m_table, 1);

    // 分页
    m_pager = new PaginationBar(panel->body());
    m_pager->setPageSize(10);
    body->addWidget(m_pager);

    root->addWidget(panel, 1);

    // 信号连接
    connect(m_btnAdd,         &QPushButton::clicked, this, &TestCaseView::onAddClicked);
    connect(m_btnView,        &QPushButton::clicked, this, &TestCaseView::onViewClicked);
    connect(m_btnEdit,        &QPushButton::clicked, this, &TestCaseView::onEditClicked);
    connect(m_btnDelete,      &QPushButton::clicked, this, &TestCaseView::onDeleteClicked);
    connect(m_btnReload,      &QPushButton::clicked, this, &TestCaseView::reload);
    connect(m_btnDownloadTpl, &QPushButton::clicked, this, &TestCaseView::onDownloadTemplateClicked);
    connect(m_searchEdit, &QLineEdit::returnPressed, this, &TestCaseView::onSearchEdited);
    connect(m_searchEdit, &QLineEdit::textChanged, this, [this](const QString &t) {
        if (t.isEmpty()) onSearchEdited();
    });
    connect(m_statusFilter, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &TestCaseView::onFilterChanged);
    connect(m_pager, &PaginationBar::pageChanged, this, &TestCaseView::onPageChanged);
    connect(m_table, &QTableWidget::doubleClicked, this, [this](const QModelIndex &) { onEditClicked(); });
    connect(m_table, &QTableWidget::cellClicked, this, [this](int row, int col) {
        if (col != COL_XML) return;
        int id = caseIdAtRow(row);
        if (id < 0) return;

        auto *tc = m_svc->getTestCase(id, this);
        if (!tc) return;

        if (!tc->fileName().isEmpty()) {
            // 有 XML → 下载：内容存于磁盘文件，按 xml_path 加载；缺失时回退为模型渲染
            QString err;
            QString xml = m_svc->loadCaseXml(id, &err);
            if (xml.isEmpty())
                xml = TestCaseXmlCodec::renderFromTestCase(tc);
            if (xml.isEmpty()) {
                QMessageBox::warning(this, QStringLiteral("下载失败"), err);
                tc->deleteLater();
                return;
            }

            const QString suggest = tc->fileName().isEmpty()
                ? QStringLiteral("测试案例_%1.xml").arg(tc->name())
                : tc->fileName();
            const QString fileName = QFileDialog::getSaveFileName(this,
                QStringLiteral("下载案例"), suggest,
                QStringLiteral("XML 文件 (*.xml)"));
            if (!fileName.isEmpty()) {
                QFile f(fileName);
                if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
                    QTextStream ts(&f);
                    ts.setEncoding(QStringConverter::Utf8);
                    ts << xml;
                    f.close();
                }
            }
        } else {
            // 无 XML → 上传（仅校验 XML 语法，宽松策略）
            const QString fileName = QFileDialog::getOpenFileName(this,
                QStringLiteral("上传测试案例"), QString(),
                QStringLiteral("XML 文件 (*.xml)"));
            if (fileName.isEmpty()) { tc->deleteLater(); return; }

            QFile f(fileName);
            if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
                QMessageBox::warning(this, QStringLiteral("上传失败"),
                                     QStringLiteral("无法读取文件。"));
                tc->deleteLater(); return;
            }
            const QByteArray xmlData = f.readAll();
            f.close();

            QString err;
            if (!TestCaseXmlCodec::parse(xmlData, tc, &err)) {
                QMessageBox::warning(this, QStringLiteral("解析失败"), err);
                tc->deleteLater(); return;
            }
            /* 文件复制进数据目录 testcases/，数据库只保存相对路径。 */
            const QString rel = TestCaseService::importXmlFile(fileName, &err);
            if (rel.isEmpty()) {
                QMessageBox::warning(this, QStringLiteral("导入失败"), err);
                tc->deleteLater(); return;
            }
            tc->setFileName(QFileInfo(fileName).fileName());
            tc->setXmlPath(rel);
            m_svc->updateTestCase(tc);
        }
        tc->deleteLater();
    });
}

void TestCaseView::reload()
{
    if (!m_svc) return;

    const QString kw = m_searchEdit->text().trimmed();
    const int statusFilter = m_statusFilter->currentData().toInt();

    int total = m_svc->totalCountFiltered(kw, statusFilter);
    m_pager->setTotalCount(total);

    const int page = m_pager->currentPage();
    auto items = m_svc->pageFiltered(kw, statusFilter, page, m_pager->pageSize(), this);

    m_table->setRowCount(items.size());
    for (int r = 0; r < items.size(); ++r) {
        auto *tc = items[r];

        // 辅助：创建 item 并在列 0 附加 id
        auto put = [&](int c, const QString &s, Qt::Alignment align = Qt::AlignVCenter | Qt::AlignLeft) {
            auto *it = new QTableWidgetItem(s);
            it->setTextAlignment(align);
            if (c == COL_SEQ) it->setData(Qt::UserRole, tc->id());
            m_table->setItem(r, c, it);
        };

        // 序号
        const int seq = (m_pager->currentPage() - 1) * m_pager->pageSize() + r + 1;
        put(COL_SEQ,     QString::number(seq), Qt::AlignCenter);
        put(COL_NAME,    tc->name());
        put(COL_VERSION, QStringLiteral("v") + tc->version(), Qt::AlignCenter);
        put(COL_DESC,    tc->description().isEmpty() ? QStringLiteral("—") : tc->description());
        put(COL_SCOPE,   tc->scope().isEmpty() ? QStringLiteral("—") : tc->scope());
        const QStringList linkedModels = m_svc->linkedTemplateCodes(tc->id());
        put(COL_LINKED_MODELS, linkedModels.isEmpty()
                                   ? QStringLiteral("未关联")
                                   : linkedModels.join(QStringLiteral("、")));
        put(COL_CREATED, tc->createdAt().toString(QStringLiteral("yyyy-MM-dd hh:mm")));
        put(COL_STATUS, tc->status() == 1 ? QStringLiteral("启用") : QStringLiteral("禁用"), Qt::AlignCenter);

        // XML 文件名列：蓝色高亮，可点击下载或上传
        {
            auto *xmlIt = new QTableWidgetItem(
                tc->fileName().isEmpty() ? QStringLiteral("上传") : tc->fileName());
            xmlIt->setTextAlignment(Qt::AlignCenter);
            xmlIt->setData(Qt::UserRole, tc->id());
            xmlIt->setForeground(QColor(QStringLiteral("#45d7ff")));
            xmlIt->setToolTip(tc->fileName().isEmpty()
                ? QStringLiteral("点击上传 XML 文件")
                : QStringLiteral("点击下载 XML 文件"));
            m_table->setItem(r, COL_XML, xmlIt);
        }

        // 禁用行灰显（XML 列保持高亮可交互）
        if (tc->status() != 1) {
            for (int c = 0; c < COL_COUNT; ++c) {
                if (c == COL_XML) continue;
                if (auto *it = m_table->item(r, c))
                    it->setForeground(QColor(QStringLiteral("#6b7ba4")));
            }
        }
    }
    qDeleteAll(items);

    // 更新面板副标题
    if (auto *gp = qobject_cast<GlassPanel*>(m_table->parentWidget()->parentWidget())) {
        gp->setSubtitle(QStringLiteral("全部 %1 条 / %2 页").arg(total).arg(m_pager->totalPages()));
    }
}

int TestCaseView::selectedCaseId() const
{
    auto sel = m_table->selectionModel()->selectedRows();
    if (sel.isEmpty()) return -1;
    return caseIdAtRow(sel.first().row());
}

int TestCaseView::caseIdAtRow(int row) const
{
    auto *it = m_table->item(row, COL_SEQ);
    return it ? it->data(Qt::UserRole).toInt() : -1;
}

void TestCaseView::onAddClicked()
{
    TestCaseEditDialog dlg(nullptr, this);
    if (dlg.exec() != QDialog::Accepted) return;
    auto *tc = new TestCase(this);
    dlg.fillTo(tc);
    if (!m_svc->addTestCase(tc))
        QMessageBox::warning(this, QStringLiteral("新建失败"), QStringLiteral("无法写入数据库，请检查日志。"));
    tc->deleteLater();
}

void TestCaseView::onEditClicked()
{
    int id = selectedCaseId();
    if (id < 0) {
        QMessageBox::information(this, QStringLiteral("请选择"), QStringLiteral("请先在表格中选中一行。"));
        return;
    }
    auto *tc = m_svc->getTestCase(id, this);
    if (!tc) {
        QMessageBox::warning(this, QStringLiteral("加载失败"), QStringLiteral("无法读取该案例。"));
        return;
    }
    TestCaseEditDialog dlg(tc, this);
    if (dlg.exec() == QDialog::Accepted) {
        dlg.fillTo(tc);
        m_svc->updateTestCase(tc);
    }
    tc->deleteLater();
}

void TestCaseView::onDeleteClicked()
{
    int id = selectedCaseId();
    if (id < 0) {
        QMessageBox::information(this, QStringLiteral("请选择"), QStringLiteral("请先选中一行。"));
        return;
    }
    auto ans = QMessageBox::question(this, QStringLiteral("删除确认"),
        QStringLiteral("确定删除 ID=%1 的案例吗？该操作不可撤销。").arg(id));
    if (ans == QMessageBox::Yes)
        m_svc->deleteTestCase(id);
}

void TestCaseView::onViewClicked()
{
    int id = selectedCaseId();
    if (id < 0) {
        QMessageBox::information(this, QStringLiteral("请选择"), QStringLiteral("请先选中一行。"));
        return;
    }
    showCaseDetail(id);
}

void TestCaseView::showCaseDetail(int id)
{
    auto *tc = m_svc->getTestCase(id, this);
    if (!tc) return;

    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("案例详情 — %1").arg(tc->name()));
    dlg.setMinimumWidth(480);
    auto *root = new QVBoxLayout(&dlg);
    root->setContentsMargins(20, 16, 20, 16);
    root->setSpacing(14);

    auto makeRow = [&](const QString &label, const QString &value) {
        auto *row = new QHBoxLayout();
        auto *l = new QLabel(label, &dlg);
        l->setStyleSheet(QStringLiteral("color:#8ea6c7; font-size:12px; min-width:72px;"));
        auto *v = new QLabel(value, &dlg);
        v->setStyleSheet(QStringLiteral("color:#c8d6e5; font-size:12px;"));
        v->setWordWrap(true);
        row->addWidget(l);
        row->addWidget(v, 1);
        return row;
    };

    root->addLayout(makeRow(QStringLiteral("案例名称"), tc->name()));
    root->addLayout(makeRow(QStringLiteral("版本"), QStringLiteral("v") + tc->version()));
    root->addLayout(makeRow(QStringLiteral("描述"), tc->description().isEmpty() ? QStringLiteral("—") : tc->description()));
    root->addLayout(makeRow(QStringLiteral("适用范围"), tc->scope().isEmpty() ? QStringLiteral("—") : tc->scope()));
    const QStringList linkedModels = m_svc->linkedTemplateCodes(tc->id());
    root->addLayout(makeRow(QStringLiteral("关联型号"), linkedModels.isEmpty()
        ? QStringLiteral("未关联") : linkedModels.join(QStringLiteral("、"))));
    root->addLayout(makeRow(QStringLiteral("状态"), tc->status() == 1 ? QStringLiteral("启用") : QStringLiteral("禁用")));
    root->addLayout(makeRow(QStringLiteral("创建时间"), tc->createdAt().toString(QStringLiteral("yyyy-MM-dd hh:mm:ss"))));

    auto *btns = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
    btns->button(QDialogButtonBox::Close)->setText(QStringLiteral("关闭"));
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    root->addWidget(btns);

    dlg.exec();
    tc->deleteLater();
}

void TestCaseView::onDownloadTemplateClicked()
{
    const QString fileName = QFileDialog::getSaveFileName(this,
        QStringLiteral("下载案例模板"),
        QStringLiteral("测试案例模板.xml"),
        QStringLiteral("XML 文件 (*.xml)"));
    if (fileName.isEmpty()) return;
    QFile f(fileName);
    if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QTextStream ts(&f);
        ts.setEncoding(QStringConverter::Utf8);
        ts << TestCaseXmlCodec::loadEmptyTemplate();
        f.close();
    }
}

void TestCaseView::onUploadClicked()
{
    const QString fileName = QFileDialog::getOpenFileName(this,
        QStringLiteral("上传测试案例"),
        QString(),
        QStringLiteral("XML 文件 (*.xml)"));
    if (fileName.isEmpty()) return;

    QFile f(fileName);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QMessageBox::warning(this, QStringLiteral("上传失败"), QStringLiteral("无法读取文件。"));
        return;
    }
    const QByteArray xmlData = f.readAll();
    f.close();

    auto *tc = new TestCase(this);
    QString err;
    if (!TestCaseXmlCodec::parse(xmlData, tc, &err)) {
        QMessageBox::warning(this, QStringLiteral("解析失败"), err);
        tc->deleteLater();
        return;
    }
    tc->setFileName(QFileInfo(fileName).fileName());
    tc->setStatus(1);

    if (!m_svc->addTestCase(tc))
        QMessageBox::warning(this, QStringLiteral("上传失败"), QStringLiteral("无法写入数据库，请检查日志。"));
    tc->deleteLater();
}

void TestCaseView::onSearchEdited()
{
    m_pager->goToPage(1);
    reload();
}

void TestCaseView::onFilterChanged()
{
    m_pager->goToPage(1);
    reload();
}

void TestCaseView::onPageChanged(int)
{
    reload();
}
