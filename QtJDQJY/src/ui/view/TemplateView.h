/** @file TemplateView.h @brief 型号管理 QML 列表的业务入口。 */
#ifndef TEMPLATEVIEW_H
#define TEMPLATEVIEW_H

#include <QObject>

class TemplateService;
class QQuickItem;

class TemplateView : public QObject
{
    Q_OBJECT
public:
    /**
     * @brief 构造继电器型号库管理视图。
     * @param svc    型号业务服务（非空）
     * @param parent 父窗口指针
     */
    explicit TemplateView(TemplateService *svc, QQuickItem *page, QObject *parent = nullptr);

public slots:
    /** @brief 重新拉取并刷新表格（按当前搜索/筛选/分页条件）。 */
    void reload();

private slots:
    /** @brief 新增型号：开启页内编辑。 */
    void onAddClicked();
    /** @brief 编辑指定型号：加载后回填并落库。 */
    void onEditClicked(int templateId);
    /** @brief 删除指定型号：二次确认后删除。 */
    void onDeleteClicked(int templateId);
    /** @brief 搜索框回车或清空：回到第 1 页并刷新。 */
    void onSearchEdited();
    /** @brief 分页切换：刷新当前页。 */
    void onPageChanged(int page);

private:
    void openEditor(int templateId);
    TemplateService *m_svc = nullptr;
    QQuickItem *m_view = nullptr;
    int m_page = 1;
};

#endif // TEMPLATEVIEW_H
