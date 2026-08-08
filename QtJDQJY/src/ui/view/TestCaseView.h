/**
 * @file TestCaseView.h
 * @brief 测试案例管理视图（分页表格 + 增删改查 + XML 上传下载 + 过滤器）。
 *
 * 顶部标题行（HeadlineH1 + HeadlineP）
 * 玻璃面板内：工具栏（搜索/状态筛选/下载模板/上传/新增/查看/编辑/删除/刷新）
 *          + 分页表格（序号/名称/版本/描述/适用范围/创建时间/XML文件）
 * 底部 PaginationBar。所有数据读写经 TestCaseService。
 */
#ifndef TESTCASEVIEW_H
#define TESTCASEVIEW_H

#include <QWidget>

class TestCaseService;
class QTableWidget;
class QLineEdit;
class QPushButton;
class QComboBox;
class PaginationBar;

class TestCaseView : public QWidget
{
    Q_OBJECT
public:
    explicit TestCaseView(TestCaseService *svc, QWidget *parent = nullptr);

public slots:
    void reload();

private slots:
    void onAddClicked();
    void onEditClicked();
    void onDeleteClicked();
    void onViewClicked();
    void onDownloadTemplateClicked();
    void onUploadClicked();
    void onSearchEdited();
    void onFilterChanged();
    void onPageChanged(int page);

private:
    void buildUi();
    int  selectedCaseId() const;
    int  caseIdAtRow(int row) const;
    void showCaseDetail(int id);        ///< 查看详情弹窗

    TestCaseService *m_svc = nullptr;

    QLineEdit    *m_searchEdit     = nullptr;
    QComboBox    *m_statusFilter   = nullptr;
    QPushButton  *m_btnDownloadTpl = nullptr;
    QPushButton  *m_btnUpload      = nullptr;
    QPushButton  *m_btnAdd         = nullptr;
    QPushButton  *m_btnView        = nullptr;
    QPushButton  *m_btnEdit        = nullptr;
    QPushButton  *m_btnDelete      = nullptr;
    QPushButton  *m_btnReload      = nullptr;
    QTableWidget *m_table          = nullptr;
    PaginationBar *m_pager         = nullptr;
};

#endif // TESTCASEVIEW_H
