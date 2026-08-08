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
class PaginationBar;

class TemplateView : public QWidget
{
    Q_OBJECT
public:
    explicit TemplateView(TemplateService *svc, QWidget *parent = nullptr);

public slots:
    void reload();

private slots:
    void onAddClicked();
    void onEditClicked(int templateId);
    void onDeleteClicked(int templateId);
    void onSearchEdited();
    void onFilterChanged();
    void onPageChanged(int page);

private:
    void buildUi();

    TemplateService *m_svc = nullptr;

    QLineEdit   *m_searchEdit     = nullptr;
    QComboBox   *m_voltageFilter  = nullptr;
    QComboBox   *m_pairFilter     = nullptr;
    QPushButton *m_btnAdd         = nullptr;
    QPushButton *m_btnReload      = nullptr;
    QTableWidget *m_table         = nullptr;
    PaginationBar *m_pager        = nullptr;
};

#endif // TEMPLATEVIEW_H
