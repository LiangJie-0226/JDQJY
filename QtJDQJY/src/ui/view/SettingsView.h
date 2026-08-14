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

/**
 * @class SettingsView
 * @brief 系统设置全页视图：左侧导航 + 右侧 QStackedWidget 分页。
 *
 * 三个页面：系统设置（按SettingMeta动态生成表单）、用户管理和关于。
 * 三个页面在构造时一次性创建；管理员访问权限由MainWindow入口统一控制，
 * 避免运行期间重新登录后出现页面集合与当前角色不一致。
 */
class SettingsView : public QWidget
{
    Q_OBJECT
public:
    /**
     * @brief 构造系统设置视图：构建 UI 并加载当前设置值与用户列表。
     * @param parent 父窗口指针
     */
    explicit SettingsView(QWidget *parent = nullptr);

    /** @brief 从 INI 重新加载所有设置值（切换回此页时调用）。 */
    void reload();

signals:
    void settingsChanged();                    ///< 「保存设置」成功后发出
    void themeChanged(const QString &themeName); ///< 保存后主题键变化时发出（参数为主题键）

private slots:
    /** @brief 「保存设置」：写入 INI/DB 并发 settingsChanged。 */
    void onSave();
    /** @brief 「重置」：从 INI 重新加载当前值。 */
    void onReset();
    /** @brief path 型设置项的「浏览」按钮：弹文件/目录选择框。 */
    void onBrowsePath();
    /** @brief 主题下拉变化时即时预览（不落盘）。 */
    void onThemePreview(int index);
    /** @brief 左侧导航点击：切换内容页并刷新用户列表。 */
    void onSectionChanged(int index);
    /** @brief 「+ 添加用户」：弹对话框创建新账号。 */
    void onAddUser();

private:
    /** @brief 构建整体 UI：左侧导航面板 + 右侧页面堆叠。 */
    void buildUi();
    /** @brief 构建「系统设置」页（滚动区 + 动态表单）。 */
    QWidget *buildConfigPage();
    /** @brief 构建「用户管理」页（工具栏 + 用户行列表）。 */
    QWidget *buildUserPage();
    /** @brief 构建「关于」页（系统信息卡片网格）。 */
    QWidget *buildAboutPage();

    /**
     * @brief 创建一个左侧导航按钮并登记到按钮组。
     * @param iconPath SVG 图标资源路径
     * @param text 按钮文本
     * @param index 对应的内容页索引
     * @return 创建好的按钮
     */
    QPushButton *createNavButton(const QString &iconPath, const QString &text, int index);

    /**
     * @brief 按 SettingMeta 元数据分组动态生成设置表单。
     * @param parentLayout 表单挂入的布局
     * @param parent 表单控件的父对象
     */
    void buildSettingForm(QVBoxLayout *parentLayout, QWidget *parent);

    /** @brief 重建用户列表（含内置 admin 与末位管理员保护逻辑）。 */
    void refreshUsers();

    /**
     * @brief 弹出「编辑用户」对话框并提交修改。
     * @param user 待编辑的用户（内置 admin 拒绝编辑）
     */
    void editUser(const User &user);

    /** @brief 从 Settings 读取各设置项当前值填入编辑器。 */
    void loadValues();
    /** @brief 把各编辑器当前值写回 Settings，并同步 system_config 到数据库。 */
    void saveValues();

    /** @brief 弹出信息提示框（标题「系统设置」）。 */
    void notifyInfo(const QString &text);
    /** @brief 弹出警告提示框（标题「系统设置」）。 */
    void notifyWarn(const QString &text);

    QHash<QString, QWidget *> m_editors;  ///< 设置键 → 编辑器控件映射
    QList<QPushButton *> m_navButtons;    ///< 左侧导航按钮列表（与页面索引一致）
    QStackedWidget *m_contentStack = nullptr; ///< 右侧内容页堆叠
    QButtonGroup *m_navGroup = nullptr;       ///< 导航按钮互斥组
    QVBoxLayout *m_userListLayout = nullptr;  ///< 用户行容器布局
    QPushButton *m_btnSave  = nullptr;    ///< 「保存设置」按钮
    QPushButton *m_btnReset = nullptr;    ///< 「重置」按钮
    QPushButton *m_btnAddUser = nullptr;  ///< 「+ 添加用户」按钮
};

#endif // SETTINGSVIEW_H
