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
    explicit TestCaseEditDialog(TestCase *tc, QWidget *parent = nullptr);

    /// 将对话框内容回填到传入的 TestCase 对象
    void fillTo(TestCase *tc) const;

private:
    void buildUi();

    QLineEdit *m_editName = nullptr;
    QLineEdit *m_editVersion = nullptr;
    QTextEdit *m_editDesc = nullptr;
    QLineEdit *m_editScope = nullptr;
    QCheckBox *m_chkActive = nullptr;

    QLabel    *m_lblXmlFile = nullptr;   ///< 显示当前 XML 文件名
    QString   m_xmlContent;               ///< 临时存储新上传的 XML 内容
    QString   m_fileName;                 ///< 临时存储新上传的文件名
};

#endif // TESTCASEEDITDIALOG_H
