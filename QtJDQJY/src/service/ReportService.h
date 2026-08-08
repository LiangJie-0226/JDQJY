/**
 * @file ReportService.h
 * @brief 测试报告生成服务（HTML/PDF 导出）。
 *
 * 把一次 TestSession 与其全部 Measurement 渲染为带工业风样式的 HTML，
 * 可直接落盘或通过 QPrinter 导出为 PDF（无需第三方依赖）。
 * 采用简单 {{key}} 模板替换机制，数据通过 SessionRepo / ResultRepo 自动获取。
 */
#ifndef REPORTSERVICE_H
#define REPORTSERVICE_H

#include <QObject>
#include <QString>
#include <QVariantMap>

/**
 * @class ReportService
 * @brief 测试报告生成服务（HTML/PDF 导出）。
 *
 * 把一次 TestSession 与其全部 Measurement 渲染为带工业风样式的 HTML，
 * 可直接落盘或通过 QPrinter 导出为 PDF（无需第三方依赖）。
 */
class ReportService : public QObject
{
    Q_OBJECT
public:
    explicit ReportService(QObject *parent = nullptr);

    /**
     * @brief 导出 PDF 报告
     * @param sessionId   测试会话 ID
     * @param outputPath  输出 PDF 的完整文件路径
     * @return 成功返回 true，失败返回 false
     */
    bool exportPdf(int sessionId, const QString &outputPath);

    /**
     * @brief 生成 HTML 字符串（调试用或自定义保存）
     * @param sessionId 测试会话 ID
     * @return 完整 HTML 字符串；若会话不存在则返回空串
     */
    QString generateHtml(int sessionId);

    /**
     * @brief 生成报告编号
     * @return 格式如 RPT-20260426-123456-789 的唯一编号
     */
    static QString generateReportId();

private:
    /// 加载内置 HTML 模板
    QString loadTemplate();

    /**
     * @brief 简单模板替换 {{key}}
     * @param tmpl 原始模板字符串
     * @param data 键值对数据
     * @return 替换后的字符串
     */
    QString renderTemplate(const QString &tmpl, const QVariantMap &data);
};

#endif // REPORTSERVICE_H
