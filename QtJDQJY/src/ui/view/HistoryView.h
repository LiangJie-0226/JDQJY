/**
 * @file HistoryView.h
 * @brief 历史记录视图（筛选 + 分页 + 详情/导出）。
 *
 * 顶部筛选行（DUT SN / 批次 / 时间范围 / 结果）→ 中央 QTableWidget →
 * 底部 PaginationBar。双击行或点「查看详情」打开 SubTaskDetailDialog。
 */
#ifndef HISTORYVIEW_H
#define HISTORYVIEW_H

#include <QString>
#include <QWidget>

class HistoryService;
class ReportService;
class QLineEdit;
class QDateTimeEdit;
class QComboBox;
class QPushButton;
class QTableWidget;
class PaginationBar;

/**
 * @class HistoryView
 * @brief 历史记录视图：筛选查询、分页表格、详情与 PDF 导出。
 *
 * 依赖 HistoryService 做分页查询、ReportService 做报告导出；
 * 双击行或点「查看详情」弹出 SubTaskDetailDialog。
 */
class HistoryView : public QWidget
{
    Q_OBJECT
public:
    /**
     * @brief 构造历史记录视图。
     * @param hist 历史会话查询服务（不接管所有权）
     * @param rep  报告导出服务（不接管所有权）
     * @param parent 父窗口指针
     */
    HistoryView(HistoryService *hist, ReportService *rep, QWidget *parent = nullptr);

public slots:
    /** @brief 按当前筛选条件重新查询并刷新表格与分页栏。 */
    void reload();
    /** @brief 刷新列表并直接打开指定子任务报告。 */
    void reloadAndOpenReport(const QString &subTaskId);

private slots:
    /** @brief 「查询」：回到第 1 页并刷新。 */
    void onSearchClicked();
    /** @brief 「重置」：清空筛选条件并刷新。 */
    void onResetClicked();
    /** @brief 「查看详情」：打开选中会话的详情对话框。 */
    void onDetailClicked();
    /** @brief 「导出选中」：将选中会话导出为 PDF。 */
    void onExportSelectedClicked();
    /** @brief 分页栏翻页后刷新表格。 */
    void onPageChanged(int);

private:
    /** @brief 构建视图 UI：筛选条 + 表格 + 分页栏。 */
    void buildUi();

    /**
     * @brief 取当前选中行的子任务 UUID。
     * @return 子任务 UUID；未选中时返回空字符串
     */
    QString selectedSubTaskId() const;

    HistoryService *m_hist = nullptr; ///< 历史会话查询服务
    ReportService  *m_rep = nullptr;  ///< 报告导出服务

    // ===== 筛选区 =====
    QLineEdit *m_dutSn = nullptr;     ///< DUT 序列号筛选框
    QLineEdit *m_dutLot = nullptr;    ///< 批次号筛选框
    QLineEdit *m_reportNo = nullptr;  ///< 报告编号筛选框
    QLineEdit *m_model = nullptr;     ///< 型号筛选框
    QLineEdit *m_testCase = nullptr;  ///< 案例筛选框
    QDateTimeEdit *m_from = nullptr;  ///< 起始时间筛选
    QDateTimeEdit *m_to = nullptr;    ///< 结束时间筛选
    QComboBox *m_result = nullptr;    ///< 结果筛选（全部/PASS/FAIL）

    // ===== 操作按钮 =====
    QPushButton *m_btnSearch = nullptr; ///< 「查询」按钮
    QPushButton *m_btnReset = nullptr;  ///< 「重置」按钮
    QPushButton *m_btnDetail = nullptr; ///< 「查看详情」按钮
    QPushButton *m_btnExport = nullptr; ///< 「导出选中 (PDF)」按钮

    QTableWidget *m_table = nullptr;    ///< 会话列表表格
    PaginationBar *m_pager = nullptr;   ///< 底部分页栏
};

#endif // HISTORYVIEW_H
