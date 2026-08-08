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

/**
 * @class SessionDetailDialog
 * @brief 历史会话详情对话框：内嵌 HTML 报告预览，支持导出 HTML/PDF。
 */
class SessionDetailDialog : public QDialog
{
    Q_OBJECT
public:
    /**
     * @brief 构造会话详情对话框。
     * @param session 目标会话（调用方持有所有权，对话框只读）
     * @param hist 历史会话服务（预留，不接管所有权）
     * @param rep  报告服务，用于生成 HTML / 导出 PDF（不接管所有权）
     * @param parent 父窗口指针
     */
    SessionDetailDialog(TestSession *session, HistoryService *hist,
                        ReportService *rep, QWidget *parent = nullptr);

private:
    /// 构建对话框 UI：顶部标题/导出按钮栏 + 报告浏览区。
    void buildUi();
    /// 调用 ReportService 生成 HTML 并填入浏览区。
    void load();
    /// 导出报告为 HTML 文件（UTF-8）。
    void exportHtml();
    /// 经 ReportService 导出报告为 PDF 文件。
    void exportPdf();

    TestSession   *m_session = nullptr; ///< 当前展示的会话
    HistoryService *m_hist = nullptr;   ///< 历史会话服务
    ReportService *m_rep = nullptr;     ///< 报告生成/导出服务
    QTextBrowser  *m_view = nullptr;    ///< HTML 报告浏览区
};

#endif // SESSIONDETAILDIALOG_H
