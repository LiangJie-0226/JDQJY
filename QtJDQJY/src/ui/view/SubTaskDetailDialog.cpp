/**
 * @file SubTaskDetailDialog.cpp
 * @brief SubTaskDetailDialog 实现：渲染报告 + 一键导出。
 */
#include "SubTaskDetailDialog.h"

#include "service/ReportService.h"

#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QStringConverter>
#include <QTextBrowser>
#include <QTextStream>
#include <QVBoxLayout>

SubTaskDetailDialog::SubTaskDetailDialog(const HistoryRecord &record,
                                         ReportService *rep,
                                         QWidget *parent)
    : QDialog(parent)
    , m_record(record)
    , m_rep(rep)
{
    setWindowTitle(QStringLiteral("测试报告详情 — %1").arg(m_record.taskNo));
    setModal(true);
    resize(880, 720);
    buildUi();
    load();
}

void SubTaskDetailDialog::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(16, 12, 16, 12);
    root->setSpacing(10);

    auto *bar = new QHBoxLayout();
    auto *title = new QLabel(QStringLiteral("测试报告"), this);
    title->setStyleSheet(QStringLiteral("color:#ebf3ff; font-size:16px; font-weight:700;"));
    auto *btnHtml = new QPushButton(QStringLiteral("导出 HTML"), this);
    btnHtml->setObjectName(QStringLiteral("GhostBtn"));
    auto *btnPdf = new QPushButton(QStringLiteral("导出 PDF"), this);
    btnPdf->setObjectName(QStringLiteral("SuccessBtn"));
    auto *btnClose = new QPushButton(QStringLiteral("关闭"), this);
    btnClose->setObjectName(QStringLiteral("GhostBtn"));
    bar->addWidget(title, 1);
    bar->addWidget(btnHtml);
    bar->addWidget(btnPdf);
    bar->addWidget(btnClose);
    root->addLayout(bar);

    m_view = new QTextBrowser(this);
    m_view->setOpenExternalLinks(false);
    root->addWidget(m_view, 1);

    connect(btnHtml, &QPushButton::clicked, this, &SubTaskDetailDialog::exportHtml);
    connect(btnPdf, &QPushButton::clicked, this, &SubTaskDetailDialog::exportPdf);
    connect(btnClose, &QPushButton::clicked, this, &QDialog::accept);
}

void SubTaskDetailDialog::load()
{
    if (!m_rep)
        return;
    m_view->setHtml(m_rep->generateHtml(m_record.subTaskId));
}

void SubTaskDetailDialog::exportHtml()
{
    if (m_record.subTaskId.isEmpty())
        return;
    const QString dut = m_record.relaySn.isEmpty()
        ? QStringLiteral("DUT") : m_record.relaySn;
    const QString def = QStringLiteral("subtask_%1_%2.html")
                            .arg(m_record.subTaskId.left(8), dut);
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出报告 (HTML)"), def,
        QStringLiteral("HTML (*.html)"));
    if (path.isEmpty())
        return;

    const QString html = m_rep->generateHtml(m_record.subTaskId);
    if (html.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("导出失败"),
                             QStringLiteral("无法生成报告内容。"));
        return;
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, QStringLiteral("导出失败"),
                             QStringLiteral("无法写入目标文件，请检查权限。"));
        return;
    }
    QTextStream out(&file);
    out.setEncoding(QStringConverter::Utf8);
    out << html;
    file.close();
    QMessageBox::information(this, QStringLiteral("导出成功"),
                             QStringLiteral("已保存到\n%1").arg(path));
}

void SubTaskDetailDialog::exportPdf()
{
    if (m_record.subTaskId.isEmpty())
        return;
    const QString dut = m_record.relaySn.isEmpty()
        ? QStringLiteral("DUT") : m_record.relaySn;
    const QString def = QStringLiteral("subtask_%1_%2.pdf")
                            .arg(m_record.subTaskId.left(8), dut);
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出报告 (PDF)"), def,
        QStringLiteral("PDF (*.pdf)"));
    if (path.isEmpty())
        return;
    const bool ok = m_rep->exportPdf(m_record.subTaskId, path);
    if (ok) {
        QMessageBox::information(this, QStringLiteral("导出成功"),
                                 QStringLiteral("已保存到\n%1").arg(path));
    } else {
        QMessageBox::warning(this, QStringLiteral("导出失败"),
                             QStringLiteral("PDF 渲染失败。"));
    }
}
