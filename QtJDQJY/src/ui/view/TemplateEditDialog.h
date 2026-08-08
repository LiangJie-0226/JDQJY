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
    /// initial==nullptr → 新增；非空 → 编辑（不直接修改原模型）
    /// service 为可选；若提供则会从 DB 加载子表与关联案例进行回填
    explicit TemplateEditDialog(const RelayTemplate *initial,
                                TemplateService *service,
                                QWidget *parent = nullptr);

    /// 把表单值（仅主表字段）填回 t；调用方再 insert/update
    void fillTo(RelayTemplate *t) const;

    /// 主表写入成功后调用：把指标配置与案例关联写入 DB
    void persistChildren(TemplateService *service, int templateId);

private:
    void buildUi(const RelayTemplate *initial);
    void buildTabBasic(QWidget *tab, const RelayTemplate *initial);
    void buildTabItems(QWidget *tab, const RelayTemplate *initial);
    void buildTabCases(QWidget *tab, const RelayTemplate *initial);

    int  enabledItemsMask() const;   ///< 从指标表聚合12 bit启用掩码
    int  requiredItemsMask() const;  ///< 从指标表聚合12 bit必测掩码
    QList<TemplateCaseMetricSelection> availableCaseMetrics() const;
    void commitCurrentCaseMetrics();
    void showCaseMetrics(int caseId);
    bool validateCaseMetrics(QString *message);

    // 标签页①：基本信息
    QLineEdit      *m_code           = nullptr;
    QLineEdit      *m_modelName      = nullptr;
    QComboBox      *m_voltageType    = nullptr;
    QSpinBox       *m_contactGroups  = nullptr;
    QDoubleSpinBox *m_ratedVoltage   = nullptr;
    QDoubleSpinBox *m_ratedCurrent   = nullptr;
    QLineEdit      *m_manufacturer   = nullptr;
    QComboBox      *m_status         = nullptr;
    QTextEdit      *m_notes          = nullptr;

    // 标签页②：测试项目（13行，接触电阻按NC/NO拆分）
    QTableWidget   *m_itemsTable     = nullptr;

    // 标签页③：关联案例
    QListWidget    *m_caseList       = nullptr;   ///< 已勾选的案例列表
    QComboBox      *m_caseAddCombo   = nullptr;   ///< 待添加案例下拉
    QListWidget    *m_caseMetricList = nullptr;   ///< 当前案例可选的型号指标
    QMap<int, QList<TemplateCaseMetricSelection>> m_caseMetrics;
    int m_currentMetricCaseId = -1;
    TemplateService *m_svc           = nullptr;   ///< 用于查询案例与子表
};

#endif // TEMPLATEEDITDIALOG_H
