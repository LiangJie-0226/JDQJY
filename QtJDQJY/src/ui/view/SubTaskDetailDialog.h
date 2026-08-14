/**
 * @file SubTaskDetailDialog.h
 * @brief 单只继电器历史记录详情对话框（含报告导出）。
 *
 * 基于新任务表 HistoryRecord，把 ReportService 生成的 HTML 展示在
 * QTextBrowser，可导出 HTML/PDF。
 */
#ifndef SUBTASKDETAILDIALOG_H
#define SUBTASKDETAILDIALOG_H

#include <QDialog>

#include "service/HistoryService.h"

class ReportService;
class QTextBrowser;

/**
 * @class SubTaskDetailDialog
 * @brief 子任务历史详情：内嵌 HTML 报告预览，支持导出 HTML/PDF。
 */
class SubTaskDetailDialog : public QDialog
{
    Q_OBJECT
public:
    SubTaskDetailDialog(const HistoryRecord &record,
                        ReportService *rep,
                        QWidget *parent = nullptr);

private:
    void buildUi();
    void load();
    void exportHtml();
    void exportPdf();

    HistoryRecord m_record;
    ReportService *m_rep = nullptr;
    QTextBrowser *m_view = nullptr;
};

#endif // SUBTASKDETAILDIALOG_H
