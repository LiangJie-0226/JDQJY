/**
 * @file LoginDialog.h
 * @brief 登录对话框（应用启动后的第一道窗口）。
 *
 * 单卡片布局：Logo / 标题 / 账号 / 密码（小眼睛显隐）/ 记住登录 / 错误提示 / 登录按钮。
 * 认证走 AuthService 单例，登录状态通过 QSettings 持久化。
 */
#ifndef LOGINDIALOG_H
#define LOGINDIALOG_H

#include <QQuickView>

/**
 * @class LoginDialog
 * @brief 登录对话框。
 *
 * 显示在主窗口之前，要求用户输入账号密码完成认证。
 * 通过 AuthService 验证，关闭窗口时返回认证结果。
 */
class LoginDialog : public QQuickView
{
    Q_OBJECT
public:
    /**
     * @brief 构造登录对话框：构建 UI、恢复记住的账号并居中屏幕。
     * @param parent 父窗口指针
     */
    explicit LoginDialog(QWindow *parent = nullptr);

    /** @return true 表示认证成功，false 表示取消或界面无法加载。 */
    bool exec();

private slots:
    /** @brief 执行登录：认证成功后持久化记住的账号并结束本次会话。 */
    void doLogin(const QString &username, const QString &password, bool remember);

private:
    bool m_authenticated = false;
};

#endif // LOGINDIALOG_H
