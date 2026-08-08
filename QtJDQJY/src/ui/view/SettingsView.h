/**
 * @file SettingsView.h
 * @brief 系统设置全页视图（嵌入主窗口堆叠）。
 *
 * 基类为 QWidget、无弹窗生命周期：
 *   - 「保存设置」立即写入 INI 并发出 settingsChanged
 *   - 「重置」从 INI 重新加载当前值（不恢复主题）
 */
#ifndef SETTINGSVIEW_H
#define SETTINGSVIEW_H

#include <QWidget>
#include <QHash>
#include <QList>

class QButtonGroup;
class QStackedWidget;
class QPushButton;
class QVBoxLayout;
struct User;

class SettingsView : public QWidget
{
    Q_OBJECT
public:
    explicit SettingsView(QWidget *parent = nullptr);

    /// 从 INI 重新加载所有设置值（切换回此页时调用）
    void reload();

signals:
    void settingsChanged();
    void themeChanged(const QString &themeName);

private slots:
    void onSave();
    void onReset();
    void onBrowsePath();
    void onThemePreview(int index);
    void onSectionChanged(int index);
    void onAddUser();

private:
    void buildUi();
    QWidget *buildConfigPage();
    QWidget *buildUserPage();
    QWidget *buildAboutPage();
    QPushButton *createNavButton(const QString &iconPath, const QString &text, int index);
    void buildSettingForm(QVBoxLayout *parentLayout, QWidget *parent);
    void refreshUsers();
    void editUser(const User &user);
    void loadValues();
    void saveValues();
    void notifyInfo(const QString &text);
    void notifyWarn(const QString &text);

    QHash<QString, QWidget *> m_editors;
    QList<QPushButton *> m_navButtons;
    QStackedWidget *m_contentStack = nullptr;
    QButtonGroup *m_navGroup = nullptr;
    QVBoxLayout *m_userListLayout = nullptr;
    QPushButton *m_btnSave  = nullptr;
    QPushButton *m_btnReset = nullptr;
    QPushButton *m_btnAddUser = nullptr;
};

#endif // SETTINGSVIEW_H
