/**
 * @file SessionDetailDialog.h
 * @brief 历史记录会话详情对话框（含报告导出）。
 *
 * 把 ReportService 渲染的 HTML 直接展示在 QTextBrowser，
 * 顶部按钮可一键导出 HTML 或 PDF 到本地。
 */
#ifndef SESSIONDETAILDIALOG_H
#define SESSIONDETAILDIALOG_H

#include <QDialog>

class TestSession;
class HistoryService;
class ReportService;
class QTextBrowser;

class SessionDetailDialog : public QDialog
{
    Q_OBJECT
public:
    SessionDetailDialog(TestSession *session, HistoryService *hist,
                        ReportService *rep, QWidget *parent = nullptr);

private:
    void buildUi();
    void load();
    void exportHtml();
    void exportPdf();

    TestSession   *m_session = nullptr;
    HistoryService *m_hist = nullptr;
    ReportService *m_rep = nullptr;
    QTextBrowser  *m_view = nullptr;
};

#endif // SESSIONDETAILDIALOG_H
