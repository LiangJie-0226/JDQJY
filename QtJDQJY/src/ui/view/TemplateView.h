/**
 * @file TemplateView.h
 * @brief 继电器型号库管理视图（分页表格 + 增删改查 + 过滤器）。
 *
 * Author : LiangJie
 * Created: 2026-04-29
 * Updated: 2026-05-06  对齐 UIv3 设计（彩色电压徽标 / 触点点阵 / 测试项标签 / 行内操作图标）
 *
 * 顶部：标题 + 「+ 新建类型」按钮
 * 工具栏：关键字搜索 + 电压/触点过滤器 + 刷新
 * 中央：QTableWidget（含自绘单元）
 * 底部：PaginationBar
 */
#ifndef TEMPLATEVIEW_H
#define TEMPLATEVIEW_H

#include <QWidget>

class TemplateService;
class QTableWidget;
class QLineEdit;
class QPushButton;
class QComboBox;
class QEvent;
class PaginationBar;

class TemplateView : public QWidget
{
    Q_OBJECT
public:
    /**
     * @brief 构造继电器型号库管理视图。
     * @param svc    型号业务服务（非空）
     * @param parent 父窗口指针
     */
    explicit TemplateView(TemplateService *svc, QWidget *parent = nullptr);

public slots:
    /** @brief 重新拉取并刷新表格（按当前搜索/筛选/分页条件）。 */
    void reload();

protected:
    /** @brief 监听表格视口尺寸变化，保持列宽按原型比例自适应。 */
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    /** @brief 新增型号：弹出编辑对话框并写入 DB。 */
    void onAddClicked();
    /** @brief 编辑指定型号：加载后回填并落库。 */
    void onEditClicked(int templateId);
    /** @brief 删除指定型号：二次确认后删除。 */
    void onDeleteClicked(int templateId);
    /** @brief 搜索框回车或清空：回到第 1 页并刷新。 */
    void onSearchEdited();
    /** @brief 电压/触点筛选变更：回到第 1 页并刷新。 */
    void onFilterChanged();
    /** @brief 分页切换：刷新当前页。 */
    void onPageChanged(int page);

private:
    /** @brief 构建标题行 + 玻璃面板 + 工具栏 + 分页表格。 */
    void buildUi();
    /** @brief 根据表格可视宽度重新分配各列，避免操作列被挤压或右侧留白。 */
    void updateColumnWidths();

    TemplateService *m_svc = nullptr;        ///< 型号业务服务

    QLineEdit   *m_searchEdit     = nullptr;  ///< 关键字搜索输入框
    QComboBox   *m_voltageFilter  = nullptr;  ///< 电压类型筛选下拉
    QComboBox   *m_pairFilter     = nullptr;  ///< 触点对数筛选下拉
    QPushButton *m_btnAdd         = nullptr;  ///< 新增型号按钮
    QPushButton *m_btnReload      = nullptr;  ///< 刷新按钮
    QTableWidget *m_table         = nullptr;  ///< 型号列表表格
    PaginationBar *m_pager        = nullptr;  ///< 底部分页栏
    bool m_columnResizePending    = false;    ///< 防止连续尺寸事件重复排队
};

#endif // TEMPLATEVIEW_H
