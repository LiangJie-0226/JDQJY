/**
 * @file TestCaseEditDialog.h
 * @brief 测试案例新增/编辑对话框。
 */
#ifndef TESTCASEEDITDIALOG_H
#define TESTCASEEDITDIALOG_H

#include <QQuickView>

class TestCase;
class QUrl;

/** @class TestCaseEditDialog @brief 管理测试案例编辑窗口和表单数据。 */
class TestCaseEditDialog : public QQuickView
{
    Q_OBJECT
public:
    /**
     * @brief 构造测试案例编辑/新增对话框。
     * @param tc     待编辑案例；为 nullptr 表示新增
     * @param parent 父窗口指针
     */
    explicit TestCaseEditDialog(const TestCase *tc, QWindow *parent = nullptr);

    /** @return true 表示确认保存，false 表示取消或表单加载失败。 */
    bool exec();

    /**
     * @brief 将对话框内容回填到传入的 TestCase 对象。
     * @param tc 接收回填数据的案例模型（不能为空）
     */
    void fillTo(TestCase *tc) const;

private slots:
    void chooseXml(const QUrl &url);
    void clearXml();
    void save();

private:
    bool m_saved = false;
    QString m_xmlPath;
    QString m_fileName;

};

#endif // TESTCASEEDITDIALOG_H
