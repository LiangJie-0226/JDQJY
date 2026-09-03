/**
 * @file TestCaseEditDialog.h
 * @brief 测试案例新增/编辑对话框。
 */
#ifndef TESTCASEEDITDIALOG_H
#define TESTCASEEDITDIALOG_H

#include <QDialog>

class TestCase;
class QLineEdit;
class QTextEdit;
class QCheckBox;
class QLabel;

class TestCaseEditDialog : public QDialog
{
    Q_OBJECT
public:
    /**
     * @brief 构造测试案例编辑/新增对话框。
     * @param tc     待编辑案例；为 nullptr 表示新增
     * @param parent 父窗口指针
     */
    explicit TestCaseEditDialog(TestCase *tc, QWidget *parent = nullptr);

    /**
     * @brief 将对话框内容回填到传入的 TestCase 对象。
     * @param tc 接收回填数据的案例模型（不能为空）
     */
    void fillTo(TestCase *tc) const;

private:
    /** @brief 构建表单 UI（名称/版本/描述/适用范围/状态/XML 上传）。 */
    void buildUi();

    QLineEdit *m_editName = nullptr;    ///< 案例名称输入框
    QLineEdit *m_editVersion = nullptr; ///< 版本输入框（默认 1.0）
    QTextEdit *m_editDesc = nullptr;    ///< 描述多行文本
    QLineEdit *m_editScope = nullptr;   ///< XML Header.scope说明字段（不参与关联判定）
    QCheckBox *m_chkActive = nullptr;   ///< 是否启用复选框

    QLabel    *m_lblXmlFile = nullptr;   ///< 显示当前 XML 文件名（或"无"）
    QString   m_xmlPath;                 ///< 已导入XML的相对路径（testcases/xxx.xml）
    QString   m_fileName;                ///< 临时存储新上传的文件名
};

#endif // TESTCASEEDITDIALOG_H
