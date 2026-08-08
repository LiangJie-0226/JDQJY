#ifndef CREATETASKDIALOG_H
#define CREATETASKDIALOG_H

#include <QDialog>
#include "model/TestPlan.h"

class QComboBox;
class QLineEdit;
class QDoubleSpinBox;
class QSpinBox;

/**
 * @file CreateTaskDialog.h
 * @brief 创建测试任务弹框。
 *
 * 内嵌三个 GlassPanel 卡片：
 *   ① 型号选择   — 继电器型号 / 批次号 / 任务模式
 *   ② 轮询次数   — 测试轮次 / 每轮间隔 / 平均模式
 *   ③ 程控电压   — 起止/步进电压、保护电流、扫描策略、自动识别开关
 *
 * 用户点「保存任务」accept() 后，调用方调 plan() 拿到 TestPlan 对象，
 * 把它喂给 TaskExecuteView::setPlan() 即生效。Dialog 不持有任何业务依赖。
 */
class CreateTaskDialog : public QDialog
{
    Q_OBJECT
public:
    /**
     * @brief 构造创建任务对话框。
     * @param initial 用于初始化控件的现有测试计划（可作为默认值）
     * @param parent 父窗口指针
     */
    explicit CreateTaskDialog(const TestPlan &initial, QWidget *parent = nullptr);

    /**
     * @brief 获取用户在对话框中配置的测试计划。
     * @return 包含所有字段值的 TestPlan 对象
     */
    TestPlan plan() const;

private:
    /**
     * @brief 构建对话框 UI：三卡片网格布局 + 页眉/页脚。
     * @param init 用于初始化各编辑器默认值的测试计划
     */
    void buildUi(const TestPlan &init);

    // 卡片①：型号选择
    QComboBox *m_model = nullptr;    ///< 继电器型号下拉框
    QLineEdit *m_lot = nullptr;      ///< 批次号输入框
    QComboBox *m_taskMode = nullptr; ///< 任务模式下拉框

    // 卡片②：轮询测试次数
    QSpinBox *m_rounds = nullptr;    ///< 测试轮次（1~50）
    QSpinBox *m_interval = nullptr;  ///< 每轮间隔 ms（0~60000）
    QComboBox *m_avgMode = nullptr;  ///< 平均模式下拉框

    // 卡片③：程控电压参数
    QDoubleSpinBox *m_startV = nullptr;  ///< 起始电压（V）
    QDoubleSpinBox *m_endV = nullptr;    ///< 终止电压（V）
    QDoubleSpinBox *m_stepV = nullptr;   ///< 步进电压（V）
    QDoubleSpinBox *m_protect = nullptr; ///< 保护电流（A）
    QComboBox *m_sweep = nullptr;        ///< 扫描策略下拉框
    QComboBox *m_autoId = nullptr;       ///< 自动识别开关下拉框
};

#endif // CREATETASKDIALOG_H
