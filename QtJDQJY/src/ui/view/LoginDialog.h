#ifndef LOGINDIALOG_H
#define LOGINDIALOG_H

#include <QDialog>

class QLineEdit;
class QCheckBox;
class QLabel;
class QPushButton;

/**
 * @class LoginDialog
 * @brief 登录对话框。
 *
 * 显示在主窗口之前，要求用户输入账号密码完成认证。
 * 通过 AuthService 验证，成功则 accept()，关闭则终止应用。
 */
class LoginDialog : public QDialog
{
    Q_OBJECT
public:
    explicit LoginDialog(QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *e) override;

private slots:
    void doLogin();

private:
    QLineEdit   *m_editUsername = nullptr;
    QLineEdit   *m_editPassword = nullptr;
    QCheckBox   *m_chkRemember  = nullptr;
    QLabel      *m_labelError   = nullptr;
    QPushButton *m_btnLogin     = nullptr;
};

#endif // LOGINDIALOG_H
