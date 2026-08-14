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
    /**
     * @brief 构造测试案例管理视图。
     * @param svc    案例业务服务（非空）
     * @param parent 父窗口指针
     */
    explicit TestCaseView(TestCaseService *svc, QWidget *parent = nullptr);

public slots:
    /** @brief 重新拉取并刷新表格（按当前搜索/筛选/分页条件）。 */
    void reload();

private slots:
    /** @brief 新增案例：弹出编辑对话框并写入 DB。 */
    void onAddClicked();
    /** @brief 编辑选中案例：加载后回填并落库。 */
    void onEditClicked();
    /** @brief 删除选中案例：二次确认后删除。 */
    void onDeleteClicked();
    /** @brief 查看选中案例详情（只读对话框）。 */
    void onViewClicked();
    /** @brief 下载空的 XML 案例模板到本地。 */
    void onDownloadTemplateClicked();
    /** @brief 上传 XML 文件并解析为新案例。 */
    void onUploadClicked();
    /** @brief 搜索框回车或清空：回到第 1 页并刷新。 */
    void onSearchEdited();
    /** @brief 状态筛选变更：回到第 1 页并刷新。 */
    void onFilterChanged();
    /** @brief 分页切换：刷新当前页。 */
    void onPageChanged(int page);

private:
    /** @brief 构建标题行 + 玻璃面板 + 工具栏 + 分页表格。 */
    void buildUi();
    /** @brief 返回当前选中行的案例 ID；无选中返回 -1。 */
    int  selectedCaseId() const;
    /** @brief 取某行的案例 ID（序号列 UserRole 携带）。 */
    int  caseIdAtRow(int row) const;
    /** @brief 查看详情弹窗。 */
    void showCaseDetail(int id);

    TestCaseService *m_svc = nullptr;        ///< 案例业务服务

    QLineEdit    *m_searchEdit     = nullptr; ///< 关键字搜索输入框
    QComboBox    *m_statusFilter   = nullptr; ///< 状态筛选下拉
    QPushButton  *m_btnDownloadTpl = nullptr; ///< 下载模板按钮
    QPushButton  *m_btnUpload      = nullptr; ///< 上传 XML 按钮
    QPushButton  *m_btnAdd         = nullptr; ///< 新增案例按钮
    QPushButton  *m_btnView        = nullptr; ///< 查看按钮
    QPushButton  *m_btnEdit        = nullptr; ///< 编辑按钮
    QPushButton  *m_btnDelete      = nullptr; ///< 删除按钮
    QPushButton  *m_btnReload      = nullptr; ///< 刷新按钮
    QTableWidget *m_table          = nullptr; ///< 案例列表表格
    PaginationBar *m_pager         = nullptr; ///< 底部分页栏
};

#endif // TESTCASEVIEW_H
