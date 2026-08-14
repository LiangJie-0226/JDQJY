/**
 * @file TemplateEditDialog.h
 * @brief 型号编辑/新增模态对话框（三标签页）。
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
 *   2) 主表写入成功后，调 persistChildren(svc, templateId) 把指标配置与案例关联落表
 */
#ifndef TEMPLATEEDITDIALOG_H
#define TEMPLATEEDITDIALOG_H

#include <QDialog>
#include <QList>
#include <QMap>
#include "model/TemplateCaseMetricSelection.h"

class RelayTemplate;
class TemplateService;
class QLineEdit;
class QSpinBox;
class QDoubleSpinBox;
class QTextEdit;
class QComboBox;
class QTableWidget;
class QListWidget;

class TemplateEditDialog : public QDialog
{
    Q_OBJECT
public:
    /**
     * @brief 构造型号编辑/新增对话框。
     * @param initial 待编辑的型号模型；为 nullptr 表示新增（不直接修改原模型）
     * @param service 业务服务（可选）；若非空则从 DB 加载子表与关联案例回填
     * @param parent  父窗口指针
     */
    explicit TemplateEditDialog(const RelayTemplate *initial,
                                TemplateService *service,
                                QWidget *parent = nullptr);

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
    void persistChildren(TemplateService *service, int templateId);

private:
    /** @brief 构建对话框整体 UI（页眉 + 三标签页 + 页脚按钮）。 */
    void buildUi(const RelayTemplate *initial);
    /** @brief 构建标签页①：基本信息表单。 */
    void buildTabBasic(QWidget *tab, const RelayTemplate *initial);
    /** @brief 构建标签页②：测试项目表格（接触电阻按 NC/NO 拆分）。 */
    void buildTabItems(QWidget *tab, const RelayTemplate *initial);
    /** @brief 构建标签页③：关联案例列表与指标勾选。 */
    void buildTabCases(QWidget *tab, const RelayTemplate *initial);

    /** @brief 从指标表聚合 12 bit 启用掩码。 */
    int  enabledItemsMask() const;
    /** @brief 从指标表聚合 12 bit 必测掩码。 */
    int  requiredItemsMask() const;
    /** @brief 收集当前已启用指标，供案例指标勾选使用。 */
    QList<TemplateCaseMetricSelection> availableCaseMetrics() const;
    /** @brief 把当前选中案例的指标勾选状态暂存到 m_caseMetrics。 */
    void commitCurrentCaseMetrics();
    /** @brief 在右侧面板渲染指定案例的可选指标。 */
    void showCaseMetrics(int caseId);
    /** @brief 校验每个关联案例至少绑定一个已启用指标；message 返回首个错误。 */
    bool validateCaseMetrics(QString *message);

    // 标签页①：基本信息
    QLineEdit      *m_code           = nullptr;  ///< 型号编码输入框
    QLineEdit      *m_modelName      = nullptr;  ///< 型号名称输入框
    QComboBox      *m_voltageType    = nullptr;  ///< 电压类型下拉框
    QSpinBox       *m_contactGroups  = nullptr;  ///< 触点对数（1~8）
    QDoubleSpinBox *m_ratedVoltage   = nullptr;  ///< 额定电压（V）
    QDoubleSpinBox *m_ratedCurrent   = nullptr;  ///< 额定电流（A）
    QLineEdit      *m_manufacturer   = nullptr;  ///< 制造商输入框
    QComboBox      *m_status         = nullptr;  ///< 状态（启用/禁用）
    QTextEdit      *m_notes          = nullptr;  ///< 备注多行文本

    // 标签页②：测试项目（13行，接触电阻按NC/NO拆分）
    QTableWidget   *m_itemsTable     = nullptr;  ///< 指标配置表格

    // 标签页③：关联案例
    QListWidget    *m_caseList       = nullptr;  ///< 已勾选的案例列表
    QComboBox      *m_caseAddCombo   = nullptr;  ///< 待添加案例下拉
    QListWidget    *m_caseMetricList = nullptr;  ///< 当前案例可选的型号指标
    QMap<int, QList<TemplateCaseMetricSelection>> m_caseMetrics;  ///< 案例ID → 指标选择
    int m_currentMetricCaseId = -1;              ///< 当前正在编辑指标的案例 ID
    TemplateService *m_svc           = nullptr;  ///< 用于查询案例与子表
};

#endif // TEMPLATEEDITDIALOG_H
