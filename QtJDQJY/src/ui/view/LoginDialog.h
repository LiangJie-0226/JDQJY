/**
 * @file LoginDialog.h
 * @brief 登录对话框（应用启动后的第一道窗口）。
 *
 * 单卡片布局：Logo / 标题 / 账号 / 密码（小眼睛显隐）/ 记住登录 / 错误提示 / 登录按钮。
 * 认证走 AuthService 单例，登录状态通过 QSettings 持久化。
 */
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
    /**
     * @brief 构造登录对话框：构建 UI、恢复记住的账号并居中屏幕。
     * @param parent 父窗口指针
     */
    explicit LoginDialog(QWidget *parent = nullptr);

protected:
    /** @brief 首次显示后应用深色标题栏（需窗口已原生化）。 */
    void showEvent(QShowEvent *e) override;

private slots:
    /** @brief 执行登录：调用 AuthService 认证，成功则持久化账号并 accept()。 */
    void doLogin();

private:
    QLineEdit   *m_editUsername = nullptr; ///< 账号输入框
    QLineEdit   *m_editPassword = nullptr; ///< 密码输入框（尾部带显隐切换）
    QCheckBox   *m_chkRemember  = nullptr; ///< 「记住登录状态」复选框
    QLabel      *m_labelError   = nullptr; ///< 错误提示标签（默认隐藏）
    QPushButton *m_btnLogin     = nullptr; ///< 「登录系统」按钮
};

#endif // LOGINDIALOG_H
