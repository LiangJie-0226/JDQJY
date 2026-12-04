/**
 * @file TemplateEditDialog.h
 * @brief 型号编辑/新增控制器（三标签页）。
 *
 * Author : LiangJie
 * Created: 2026-04-29
 * Updated: 2026-05-07  使用 TemplateItemConfig 替代 TemplateItem
 *
 * 标签页：
 *   ① 基本信息 — 型号编码/名称/电压/触点/制造商/状态
 *   ② 测试项目 — 13 行（接触电阻 NC/NO 拆分），每行编辑 启用/必测/下限/上限
 *   ③ 关联案例 — 真实多对多绑定（基于 template_case_link）
 *
 * 流程：
 *   1) 调用方先 fillTo() 把表单值写回 RelayTemplate 并 add/update 主表
 *   2) 通过 saveConfiguration 将型号、指标配置和案例关联一起保存
 */
#ifndef TEMPLATEEDITDIALOG_H
#define TEMPLATEEDITDIALOG_H

#include <QObject>
#include <QVariantList>

class QQuickItem;
#include <QList>
#include <QMap>
#include <QSet>
#include "model/TemplateCaseMetricSelection.h"

class RelayTemplate;
class TemplateService;

/** @class TemplateEditDialog @brief 管理型号配置表单及关联数据。 */
class TemplateEditDialog : public QObject
{
    Q_OBJECT
public:
    /**
     * @brief 连接型号编辑表单。
     * @param initial 待编辑的型号模型；为 nullptr 表示新增（不直接修改原模型）
     * @param service 业务服务（可选）；若非空则从 DB 加载子表与关联案例回填
     * @param editor QML 编辑页根对象
     * @param parent 控制器父对象
     */
    explicit TemplateEditDialog(const RelayTemplate *initial,
                                TemplateService *service,
                                QQuickItem *editor, QObject *parent = nullptr);

    /** @return true 表示三个编辑分区均已加载，false 表示界面不完整。 */
    bool isReady() const;

    /**
     * @brief 把表单值（仅主表字段）回填到目标模型。
     * @param t 接收回填数据的 RelayTemplate 对象（不能为空）
     */
    void fillTo(RelayTemplate *t) const;

    /**
     * @brief 主表写入成功后调用：把指标配置与案例关联落库。
     * @param service    业务服务
     * @param templateId 已写入主表的型号 ID
     */
    bool saveConfiguration(TemplateService *service, RelayTemplate *model, bool creating, QString *error);

signals:
    void saved();
    void cancelled();

private slots:
    void saveEditor();
    void changeSection(int index);
    void showCaseMetrics(int caseId);
    void changeCaseLink(int caseId, bool linked);
    void changeCaseMetric(int bit, bool checked);
    void addMetric(int index);
    void removeMetric(int row);
    void editMetric(int index, bool enabled, bool required, const QString &minimum, const QString &maximum);

private:
    /** @brief 构建对话框整体 UI（页眉 + 三标签页 + 页脚按钮）。 */
    void buildUi(const RelayTemplate *initial);
    /** @brief 构建标签页①：基本信息表单。 */
    void buildTabBasic(const RelayTemplate *initial);
    /** @brief 构建标签页②：测试项目表格（接触电阻按 NC/NO 拆分）。 */
    void buildTabItems(const RelayTemplate *initial);
    /** @brief 构建标签页③：关联案例列表与指标勾选。 */
    void buildTabCases(const RelayTemplate *initial);

    /** @brief 从指标表聚合 12 bit 启用掩码。 */

    /** @brief 从指标表聚合 12 bit 必测掩码。 */

    /** @brief 收集当前已启用指标，供案例指标勾选使用。 */
    QList<TemplateCaseMetricSelection> availableCaseMetrics(int caseId) const;
    /** @brief 校验每个关联案例至少绑定一个已启用指标；message 返回首个错误。 */
    bool validateCaseMetrics(QString *message);

    // 标签页①：基本信息
    QQuickItem *m_editor = nullptr;
    QQuickItem *m_basic = nullptr;

    // 标签页②：测试项目（13行，接触电阻按NC/NO拆分）
    QQuickItem *m_items = nullptr;
    QVariantList m_metricRows;
    QVariantList m_metricDefinitions;
    void refreshMetricRows();

    // 标签页③：关联案例
    QQuickItem *m_cases = nullptr;
    QMap<int, QString> m_caseNames;
    QSet<int> m_ratedOrAgingCases;
    QSet<int> m_stepUpCases;
    int m_templateId = -1;
    QMap<int, QList<TemplateCaseMetricSelection>> m_caseMetrics;  ///< 案例ID → 指标选择
    int m_currentMetricCaseId = -1;              ///< 当前正在编辑指标的案例 ID
    TemplateService *m_svc           = nullptr;  ///< 用于查询案例与子表
};

#endif // TEMPLATEEDITDIALOG_H
