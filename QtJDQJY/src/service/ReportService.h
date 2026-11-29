/**
 * @file ReportService.h
 * @brief 测试报告生成服务（HTML/PDF 导出）。
 *
 * 报告基于新任务表：一个 sub_task（一只被测继电器）对应一份报告，
 * 明细来自 measure_record。
 */
#ifndef REPORTSERVICE_H
#define REPORTSERVICE_H

#include <QObject>
#include <QString>
#include <QVariantMap>

class Database;

/**
 * @class ReportService
 * @brief 生成单只继电器测量报告，支持 HTML 预览与 PDF 导出。
 */
class ReportService : public QObject
{
    Q_OBJECT
public:
    explicit ReportService(QObject *parent = nullptr);

    /** @brief 导出 PDF 报告。工作线程须传入该线程创建的 mainSource 和非 null 公司名称快照。 */
    bool exportPdf(const QString &subTaskId, const QString &outputPath,
                   const QString &archivePath = QString(),
                   Database *mainSource = nullptr, const QString &companyName = QString());

    /** @brief 生成 HTML 字符串；子任务不存在时返回空串。 */
    QString generateHtml(const QString &subTaskId, const QString &archivePath = QString(),
                         Database *mainSource = nullptr, const QString &companyName = QString());

private:
    QString loadTemplate();
    QString renderTemplate(const QString &tmpl, const QVariantMap &data);
};

#endif // REPORTSERVICE_H
