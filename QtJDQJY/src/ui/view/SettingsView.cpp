/**
 * @file SettingsView.cpp
 * @brief UIv3 风格系统管理页：系统配置、用户管理与系统信息。
 */
#include "SettingsView.h"
#include <QQuickItem>
#include <QJSValue>
#include <cmath>
#include <algorithm>
#include "service/AuthService.h"
#include "ui/widget/IndustrialFilePicker.h"
#include "util/SettingMeta.h"
#include "util/Settings.h"
#include "util/ThemeManager.h"

namespace {
/// 角色键 → 中文显示文本（admin→管理员，其他→操作员）。
QString roleText(const QString &role)
{
    return role == "admin" ? QStringLiteral("管理员") : QStringLiteral("操作员");
}

/// 取用户头像首字符（显示名优先，退化为账号首字母大写）。
QString userInitial(const User &user)
{
    const QString source = !user.displayName.isEmpty() ? user.displayName : user.username;
    return source.left(1).toUpper();
}

}

/**
 * @brief 构造函数：构建 UI 并加载设置值与用户列表。
 * @param parent 父窗口指针
 */
SettingsView::SettingsView(QQuickItem *page, QObject *parent)
    : QObject(parent)
{
    buildUi(page);
    loadValues();
    refreshUsers();
}

/// 重新加载设置值与用户列表（切回本页时由主窗口调用）。
void SettingsView::reload()
{
    loadValues();
    refreshUsers();
}

/**
 * @brief 构建整体UI：左侧固定宽导航面板和右侧分页容器。
 *
 * 系统设置、用户管理和关于页面始终一次性创建。管理员访问控制统一由
 * MainWindow的系统设置入口执行，避免切换账号后因页面没有重建而缺少子页。
 */
void SettingsView::buildUi(QQuickItem *root)
{
    if (!root)
        return;
    QVariantList entries;
    for (const auto &item : Settings::instance()->systemConfigByCategory(QStringLiteral("关于")))
        entries.append(QVariantMap{{"label", item.first}, {"value", item.second}});
    root->setProperty("information", entries);
    connect(root, SIGNAL(sectionRequested(int)), this, SLOT(onSectionChanged(int)));
    m_configView = root->findChild<QQuickItem *>(QStringLiteral("systemConfiguration"));
    m_users = root->findChild<QQuickItem *>(QStringLiteral("userManagement"));
    if (m_configView) {
        connect(m_configView, SIGNAL(saveRequested(QVariant)), this, SLOT(saveValues(QVariant)));
        connect(m_configView, SIGNAL(resetRequested()), this, SLOT(onReset()));
        connect(m_configView, SIGNAL(themePreview(QString)), this, SLOT(previewTheme(QString)));
        connect(m_configView, SIGNAL(browseRequested(QString,bool,QString)),
                this, SLOT(browsePath(QString,bool,QString)));
    }
    if (m_users) {
        connect(m_users, SIGNAL(saveRequested(int,QString,QString,QString,QString)),
                this, SLOT(saveUser(int,QString,QString,QString,QString)));
        connect(m_users, SIGNAL(addRequested()), this, SLOT(onAddUser()));
        connect(m_users, SIGNAL(editRequested(int)), this, SLOT(editUserById(int)));
        connect(m_users, SIGNAL(deleteConfirmed(int)), this, SLOT(deleteUserById(int)));
    }
}

void SettingsView::browsePath(const QString &key, bool directory, const QString &currentPath)
{
    const IndustrialFilePicker picker;
    const auto selected = picker.choose(m_configView,
        directory ? IndustrialFilePicker::Directory : IndustrialFilePicker::OpenFile,
        directory ? tr("选择文件夹") : tr("选择文件"),
        QUrl::fromLocalFile(currentPath), {}, {});
    if (!selected.isLocalFile())
        return;
    QMetaObject::invokeMethod(m_configView, "edit",
                              Q_ARG(QVariant, key), Q_ARG(QVariant, selected.toLocalFile()));
}

/// 从 Settings 读取各设置项（缺省用 meta.defaultValue）并按类型回填编辑器。
void SettingsView::loadValues()
{
    auto *page = m_configView;
    if (!page)
        return;
    QVariantList fields;
    for (const auto &meta : defaultSettingMetas()) {
        auto options = meta.options;
        auto value = Settings::instance()->value(meta.key, meta.defaultValue);
        if (meta.key == QStringLiteral("system_config/theme")) {
            options = {QStringLiteral("dark_industrial"), QStringLiteral("light")};
            if (!options.contains(value.toString()))
                value = QStringLiteral("dark_industrial");
        }
        fields.append(QVariantMap{
            {"key", meta.key}, {"label", meta.label}, {"group", meta.group},
            {"type", meta.type}, {"tip", meta.tip}, {"options", options},
            {"value", value},
            {"directory", meta.key.contains("dir", Qt::CaseInsensitive)}
        });
    }
    page->setProperty("fields", fields);
}

void SettingsView::saveValues(const QVariant &edits)
{
    auto *page = m_configView;
    if (!page || AuthService::instance()->currentUser().userRole() != UserRole::Administrator)
        return;
    const QVariantMap submitted = edits.metaType() == QMetaType::fromType<QJSValue>()
        ? edits.value<QJSValue>().toVariant().toMap() : edits.toMap();
    if (submitted.isEmpty())
        return;
    QVariantMap normalized;
    for (const auto &meta : defaultSettingMetas()) {
        if (!submitted.contains(meta.key))
            continue;
        QVariant value = submitted.value(meta.key);
        if (meta.type == "spin" || meta.type == "doublespin") {
            bool ok = false;
            const double number = value.toString().toDouble(&ok);
            if (!ok || !std::isfinite(number) || number < meta.min.toDouble()
                || number > meta.max.toDouble() || (meta.type == "spin" && std::floor(number) != number)) {
                page->setProperty("feedback", tr("请检查「%1」，允许范围为 %2～%3。")
                    .arg(meta.label, meta.min.toString(), meta.max.toString()));
                return;
            }
            value = meta.type == "spin" ? QVariant(int(number)) : QVariant(number);
        } else if (meta.type == "combo") {
            if (meta.key == QStringLiteral("system_config/theme")) {
                if (value != QStringLiteral("light") && value != QStringLiteral("dark_industrial"))
                    return;
            } else if (!meta.options.contains(value.toString())) {
                return;
            }
        } else if (meta.type == "check") {
            value = value.toBool();
        } else {
            value = value.toString().trimmed();
        }
        normalized.insert(meta.key, value);
    }
    auto *settings = Settings::instance();
    for (auto it = normalized.cbegin(); it != normalized.cend(); ++it)
        settings->setValue(it.key(), it.value());
    settings->syncSystemConfigToDb();
    if (normalized.contains("system_config/theme"))
        emit themeChanged(normalized.value("system_config/theme").toString());
    emit settingsChanged();
    page->setProperty("feedback", tr("设置已保存。"));
}

/**
 * @brief 重建用户列表：清空旧行后按 AuthService::allUsers() 逐行生成
 *        （头像/名称/角色徽标/编辑/删除），内置 admin 禁编辑删除，
 *        删除前校验当前用户与末位管理员保护。
 */
void SettingsView::refreshUsers()
{
    auto *page = m_users;
    if (!page)
        return;
    auto *auth = AuthService::instance();
    QVariantList rows;
    if (auth->currentUser().userRole() == UserRole::Administrator) {
        const auto users = auth->allUsers();
        const auto adminCount = std::count_if(users.cbegin(), users.cend(), [](const User &user) {
            return user.userRole() == UserRole::Administrator;
        });
        for (const auto &user : users) {
            const bool editable = user.username != QStringLiteral("admin");
            rows.append(QVariantMap{
                {"id", user.userId}, {"username", user.username},
                {"name", user.displayName.isEmpty() ? user.username : user.displayName},
                {"role", roleText(user.role)}, {"lastLogin", user.lastLogin},
                {"editable", editable}, {"removable", editable && auth->currentUser().userId != user.userId
                    && (user.userRole() != UserRole::Administrator || adminCount > 1)}
            });
        }
    }
    page->setProperty("users", rows);
}

/// 「保存设置」槽：落盘所有设置项，发 settingsChanged 并提示成功。
void SettingsView::editUserById(int id)
{
    auto *auth = AuthService::instance();
    if (auth->currentUser().userRole() != UserRole::Administrator)
        return;
    for (const auto &user : auth->allUsers()) {
        if (user.userId == id) {
            editUser(user);
            return;
        }
    }
}

void SettingsView::deleteUserById(int id)
{
    auto *auth = AuthService::instance();
    if (auth->currentUser().userRole() != UserRole::Administrator
        || auth->currentUser().userId == id)
        return;
    const auto users = auth->allUsers();
    for (const auto &user : users) {
        if (user.userId != id || user.username == QStringLiteral("admin"))
            continue;
        if (user.userRole() == UserRole::Administrator
            && std::count_if(users.cbegin(), users.cend(), [](const User &candidate) {
                return candidate.userRole() == UserRole::Administrator;
            }) <= 1)
            return;
        const bool deleted = auth->deleteUser(id);
        refreshUsers();
        if (auto *page = m_users)
            page->setProperty("feedback", deleted ? tr("用户已删除。") : tr("删除失败，请检查数据库状态。"));
        return;
    }
}

void SettingsView::onReset()
{
    loadValues();
    previewTheme(Settings::instance()->value(QStringLiteral("system_config/theme"),
                                            QStringLiteral("dark_industrial")).toString());
    if (auto *page = m_configView)
        page->setProperty("feedback", tr("已从配置文件重新加载。"));
}

void SettingsView::previewTheme(const QString &theme)
{
    ThemeManager::instance()->loadTheme(theme);
}

/// 导航切换槽：切到对应内容页并顺带刷新用户列表。
void SettingsView::onSectionChanged(int index)
{
    refreshUsers();
}

/**
 * @brief 弹出「编辑用户」对话框：账号只读，可改显示名/新密码（留空不改）/角色；
 *        内置 admin 拒绝编辑，保存后刷新列表。
 * @param user 待编辑用户
 */
void SettingsView::editUser(const User &user)
{
    if (user.username == QStringLiteral("admin"))
        return;
    if (auto *page = m_users) {
        page->setProperty("form", QVariantMap{{"id", user.userId}, {"username", user.username},
            {"name", user.displayName}, {"role", user.role}});
    }
}

void SettingsView::onAddUser()
{
    if (AuthService::instance()->currentUser().userRole() != UserRole::Administrator)
        return;
    if (auto *page = m_users)
        page->setProperty("form", QVariantMap{{"id", -1}, {"role", QStringLiteral("operator")}});
}

void SettingsView::saveUser(int id, const QString &username, const QString &displayName,
                            const QString &password, const QString &role)
{
    auto *auth = AuthService::instance();
    auto *page = m_users;
    if (!page || auth->currentUser().userRole() != UserRole::Administrator
        || (role != QStringLiteral("operator") && role != QStringLiteral("admin")))
        return;
    const QString account = username.trimmed();
    if (account.isEmpty() || ((id < 0 || !password.isEmpty()) && password.size() < 6)) {
        page->setProperty("feedback", tr("账号不能为空，设置的密码至少 6 位。"));
        return;
    }
    const QString name = displayName.trimmed().isEmpty() ? account : displayName.trimmed();
    bool ok = false;
    if (id < 0) {
        ok = auth->createUser(account, password, name, role);
    } else {
        for (const auto &user : auth->allUsers()) {
            if (user.userId == id && user.username == account && account != QStringLiteral("admin")) {
                ok = auth->updateUser(id, name, role, password);
                break;
            }
        }
    }
    if (ok) {
        page->setProperty("form", QVariant());
        refreshUsers();
    }
    page->setProperty("feedback", ok ? tr("用户已保存。") : tr("保存失败，请检查账号或数据库状态。"));
}
