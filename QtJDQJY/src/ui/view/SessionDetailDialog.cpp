/**
 * @file SessionDetailDialog.cpp
 * @brief SessionDetailDialog 实现：渲染报告 + 一键导出。
 */
#include "SessionDetailDialog.h"
#include "model/TestSession.h"
#include "model/Measurement.h"
#include "service/HistoryService.h"
#include "service/ReportService.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QPushButton>
#include <QTextBrowser>
#include <QFileDialog>
#include <QMessageBox>
#include <QLabel>
#include <QFile>
#include <QTextStream>

/**
 * @brief 构造函数：设置标题/模态/尺寸，构建 UI 并加载报告内容。
 * @param session 目标会话
 * @param hist 历史会话服务
 * @param rep  报告服务
 * @param parent 父窗口指针
 */
SessionDetailDialog::SessionDetailDialog(TestSession *session, HistoryService *hist,
                                         ReportService *rep, QWidget *parent)
    : QDialog(parent), m_session(session), m_hist(hist), m_rep(rep)
{
    setWindowTitle(QString("测试报告详情 — Session #%1").arg(session ? session->id() : 0));
    setModal(true);
    resize(880, 720);
    buildUi();
    load();
}

/**
 * @brief 构建对话框 UI：顶部标题与导出/关闭按钮栏 + QTextBrowser 报告浏览区。
 */
void SessionDetailDialog::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(16, 12, 16, 12);
    root->setSpacing(10);

    // ===== 顶部栏：标题 + 导出/关闭按钮 =====
    auto *bar = new QHBoxLayout();
    auto *title = new QLabel("测试报告", this);
    title->setStyleSheet("color:#ebf3ff; font-size:16px; font-weight:700;");
    auto *btnHtml = new QPushButton("导出 HTML", this);
    btnHtml->setObjectName("GhostBtn");
    auto *btnPdf  = new QPushButton("导出 PDF", this);
    btnPdf->setObjectName("SuccessBtn");
    auto *btnClose = new QPushButton("关闭", this);
    btnClose->setObjectName("GhostBtn");
    bar->addWidget(title, 1);
    bar->addWidget(btnHtml);
    bar->addWidget(btnPdf);
    bar->addWidget(btnClose);
    root->addLayout(bar);

    // ===== 报告浏览区 =====
    m_view = new QTextBrowser(this);
    m_view->setOpenExternalLinks(false);
    root->addWidget(m_view, 1);

    connect(btnHtml,  &QPushButton::clicked, this, &SessionDetailDialog::exportHtml);
    connect(btnPdf,   &QPushButton::clicked, this, &SessionDetailDialog::exportPdf);
    connect(btnClose, &QPushButton::clicked, this, &QDialog::accept);
}

/// 加载报告：经 ReportService 生成 HTML 并显示到浏览区。
void SessionDetailDialog::load()
{
    if (!m_session || !m_rep) return;
    m_view->setHtml(m_rep->generateHtml(m_session->id()));
}

/// 导出 HTML：弹保存对话框，将生成的报告以 UTF-8 写入目标文件。
void SessionDetailDialog::exportHtml()
{
    if (!m_session) return;
    QString def = QString("session_%1_%2.html")
                  .arg(m_session->id())
                  .arg(m_session->dutSn().isEmpty() ? "DUT" : m_session->dutSn());
    QString path = QFileDialog::getSaveFileName(this, "导出报告 (HTML)", def, "HTML (*.html)");
    if (path.isEmpty()) return;

    QString html = m_rep->generateHtml(m_session->id());
    if (html.isEmpty()) {
        QMessageBox::warning(this, "导出失败", "无法生成报告内容。");
        return;
    }

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "导出失败", "无法写入目标文件，请检查权限。");
        return;
    }
    QTextStream out(&f);
    out.setEncoding(QStringConverter::Utf8);
    out << html;
    f.close();

    QMessageBox::information(this, "导出成功", "已保存到\n" + path);
}

/// 导出 PDF：弹保存对话框，经 ReportService 渲染并导出 PDF。
void SessionDetailDialog::exportPdf()
{
    if (!m_session) return;
    QString def = QString("session_%1_%2.pdf")
                  .arg(m_session->id())
                  .arg(m_session->dutSn().isEmpty() ? "DUT" : m_session->dutSn());
    QString path = QFileDialog::getSaveFileName(this, "导出报告 (PDF)", def, "PDF (*.pdf)");
    if (path.isEmpty()) return;
    bool ok = m_rep->exportPdf(m_session->id(), path);
    if (ok) QMessageBox::information(this, "导出成功", "已保存到\n" + path);
    else    QMessageBox::warning(this, "导出失败", "PDF 渲染失败。");
}
