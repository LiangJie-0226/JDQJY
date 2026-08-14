/**
 * @file SettingsView.cpp
 * @brief UIv3 风格系统管理页：系统配置、用户管理与系统信息。
 */
#include "SettingsView.h"
#include "service/AuthService.h"
#include "ui/widget/GlassPanel.h"
#include "util/SettingMeta.h"
#include "util/Settings.h"
#include "util/ThemeManager.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDebug>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QMessageBox>
#include <QPushButton>
#include <QPixmap>
#include <QScrollArea>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>

#ifndef APP_VERSION
#define APP_VERSION "dev"
#endif

namespace {
/**
 * @brief 加载导航 SVG 并按图标状态重着色（Normal/Active/Disabled 各一套）。
 * @param path SVG 资源路径
 * @param size 输出图标尺寸
 * @return 多状态 QIcon；文件不可读时返回空图标
 */
QIcon makeSettingsNavIcon(const QString &path, const QSize &size = QSize(18, 18))
{
    auto loadWithColor = [&](const QColor &color) -> QPixmap {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
            return {};

        QByteArray data = f.readAll();
        const QByteArray hex = color.name(QColor::HexRgb).toUtf8();
        data.replace("#8ea6c7", hex);
        data.replace("#7fb8d8", hex);

        QPixmap pixmap;
        if (!pixmap.loadFromData(data, "SVG"))
            return {};

        return pixmap.scaled(size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    };

    QIcon icon;
    icon.addPixmap(loadWithColor(QColor("#8ea6c7")), QIcon::Normal, QIcon::Off);
    icon.addPixmap(loadWithColor(QColor("#45d7ff")), QIcon::Normal, QIcon::On);
    icon.addPixmap(loadWithColor(QColor("#c6f6ff")), QIcon::Active, QIcon::Off);
    icon.addPixmap(loadWithColor(QColor("#55d8ff")), QIcon::Active, QIcon::On);
    icon.addPixmap(loadWithColor(QColor("#40556d")), QIcon::Disabled, QIcon::Off);
    return icon;
}

/// 创建分组标题标签（objectName=SettingsSectionTitle）。
QLabel *makeSectionTitle(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName("SettingsSectionTitle");
    return label;
}

/// 创建弱化说明文本标签（自动换行）。
QLabel *makeSubtleText(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName("SettingsMutedText");
    label->setWordWrap(true);
    return label;
}

/// 创建徽标标签（kind 属性驱动配色，如 online/info）。
QLabel *makeBadge(const QString &text, const QString &kind, QWidget *parent)
{
    auto *badge = new QLabel(text, parent);
    badge->setObjectName("SettingsBadge");
    badge->setProperty("kind", kind);
    return badge;
}

/// 创建无边框卡片容器（默认 objectName=SettingsCard）。
QFrame *makeCard(QWidget *parent, const QString &objectName = QStringLiteral("SettingsCard"))
{
    auto *card = new QFrame(parent);
    card->setObjectName(objectName);
    card->setFrameShape(QFrame::NoFrame);
    return card;
}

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
SettingsView::SettingsView(QWidget *parent)
    : QWidget(parent)
{
    buildUi();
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
void SettingsView::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(20, 16, 20, 16);
    root->setSpacing(16);

    auto *grid = new QHBoxLayout();
    grid->setSpacing(20);

    auto *navPanel = makeCard(this, QStringLiteral("SettingsNavPanel"));
    navPanel->setFixedWidth(220);
    auto *navLayout = new QVBoxLayout(navPanel);
    navLayout->setContentsMargins(12, 12, 12, 12);
    navLayout->setSpacing(8);

    m_navGroup = new QButtonGroup(this);
    m_navGroup->setExclusive(true);

    m_contentStack = new QStackedWidget(this);

    int pageIndex = 0;
    auto addNavPage = [&](const QString &iconPath, const QString &text, QWidget *page) {
        auto *button = createNavButton(iconPath, text, pageIndex);
        navLayout->addWidget(button);
        m_contentStack->addWidget(page);
        ++pageIndex;
    };

    addNavPage(QStringLiteral(":/icons/nav-config.svg"),
               QStringLiteral("系统设置"),
               buildConfigPage());
    addNavPage(QStringLiteral(":/icons/nav-users.svg"), QStringLiteral("用户管理"), buildUserPage());
    addNavPage(QStringLiteral(":/icons/nav-about.svg"), QStringLiteral("关于"), buildAboutPage());

    navLayout->addStretch();

    grid->addWidget(navPanel);
    grid->addWidget(m_contentStack, 1);
    root->addLayout(grid, 1);

    if (!m_navButtons.isEmpty())
        m_navButtons.first()->setChecked(true);
}

/**
 * @brief 创建导航按钮：多状态图标、互斥勾选，点击切换到对应内容页。
 * @param iconPath SVG 图标资源路径
 * @param text 按钮文本
 * @param index 内容页索引
 * @return 创建好的按钮
 */
QPushButton *SettingsView::createNavButton(const QString &iconPath, const QString &text, int index)
{
    auto *button = new QPushButton(text, this);
    button->setObjectName("SettingsNavItem");
    button->setCheckable(true);
    button->setCursor(Qt::PointingHandCursor);
    button->setMinimumHeight(40);
    button->setIcon(makeSettingsNavIcon(iconPath));
    button->setIconSize(QSize(18, 18));
    m_navGroup->addButton(button, index);
    m_navButtons.append(button);
    connect(button, &QPushButton::clicked, this, [this, index]() {
        onSectionChanged(index);
    });
    return button;
}

/// 构建「系统设置」页：竖向滚动区内嵌动态设置表单。
QWidget *SettingsView::buildConfigPage()
{
    auto *page = new QWidget(this);
    auto *root = new QVBoxLayout(page);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(14);

    auto *scroll = new QScrollArea(page);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto *body = new QWidget(scroll);
    auto *layout = new QVBoxLayout(body);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(14);

    buildSettingForm(layout, body);
    layout->addStretch();

    scroll->setWidget(body);
    root->addWidget(scroll);
    return page;
}

/**
 * @brief 按 SettingMeta 元数据分组生成「运行配置」表单：
 *        每组一个标题 + 两列网格，按 type 创建对应编辑器并登记到 m_editors；
 *        末尾追加「重置/保存设置」按钮，主题下拉接即时预览。
 * @param parentLayout 表单挂入的布局
 * @param parent 表单控件的父对象
 */
void SettingsView::buildSettingForm(QVBoxLayout *parentLayout, QWidget *parent)
{
    auto *panel = new GlassPanel(QStringLiteral("运行配置"), QString(), parent);
    auto *bodyLayout = new QVBoxLayout(panel->body());
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->setSpacing(14);

    QMap<QString, QList<SettingMeta>> groups;
    for (const auto &meta : defaultSettingMetas()) {
        const QString groupName = meta.group.trimmed().isEmpty()
                                      ? QStringLiteral("其他配置")
                                      : meta.group.trimmed();
        groups[groupName].append(meta);
    }

    for (auto it = groups.begin(); it != groups.end(); ++it) {
        bodyLayout->addWidget(makeSectionTitle(it.key(), panel->body()));
        auto *grid = new QGridLayout();
        grid->setHorizontalSpacing(12);
        grid->setVerticalSpacing(12);
        grid->setColumnStretch(1, 1);
        grid->setColumnStretch(4, 1);

        int row = 0;
        int colBase = 0;
        for (const auto &meta : it.value()) {
            QWidget *editor = nullptr;
            QWidget *trail = nullptr;

            if (meta.type == "line") {
                editor = new QLineEdit(panel->body());
            } else if (meta.type == "spin") {
                auto *spin = new QSpinBox(panel->body());
                spin->setRange(meta.min.toInt(), meta.max.toInt());
                spin->setSingleStep(static_cast<int>(meta.step));
                editor = spin;
            } else if (meta.type == "doublespin") {
                auto *spin = new QDoubleSpinBox(panel->body());
                spin->setRange(meta.min.toDouble(), meta.max.toDouble());
                spin->setSingleStep(meta.step);
                spin->setDecimals(2);
                editor = spin;
            } else if (meta.type == "combo") {
                auto *combo = new QComboBox(panel->body());
                if (meta.key == "system_config/theme") {
                    combo->addItem(QStringLiteral("工业深蓝（Tech Dark）"), "dark_industrial");
                    combo->addItem(QStringLiteral("浅色"), "light");
                } else {
                    for (const QString &opt : meta.options)
                        combo->addItem(opt, opt);
                }
                editor = combo;
            } else if (meta.type == "check") {
                editor = new QCheckBox(panel->body());
            } else if (meta.type == "path") {
                auto *edit = new QLineEdit(panel->body());
                auto *btn = new QPushButton(QStringLiteral("浏览"), panel->body());
                btn->setObjectName("GhostBtn");
                btn->setProperty("settingKey", meta.key);
                btn->setFixedWidth(64);
                connect(btn, &QPushButton::clicked, this, &SettingsView::onBrowsePath);
                editor = edit;
                trail = btn;
            }

            if (!editor) {
                qWarning().noquote()
                    << QStringLiteral("[系统设置] 无法识别配置项%1的控件类型：%2")
                           .arg(meta.key, meta.type);
                continue;
            }
            if (m_editors.contains(meta.key)) {
                qWarning().noquote()
                    << QStringLiteral("[系统设置] 配置键重复，已忽略后项：%1")
                           .arg(meta.key);
                editor->deleteLater();
                if (trail)
                    trail->deleteLater();
                continue;
            }
            editor->setToolTip(meta.tip);
            m_editors[meta.key] = editor;

            auto *label = new QLabel(meta.label, panel->body());
            label->setObjectName("SettingsFormLabel");
            grid->addWidget(label, row, colBase);
            grid->addWidget(editor, row, colBase + 1);
            if (trail)
                grid->addWidget(trail, row, colBase + 2);

            colBase = (colBase == 0) ? 3 : 0;
            if (colBase == 0) ++row;
        }
        bodyLayout->addLayout(grid);
    }

    auto *foot = new QHBoxLayout();
    foot->setSpacing(10);
    m_btnReset = new QPushButton(QStringLiteral("重置"), panel->body());
    m_btnReset->setObjectName("GhostBtn");
    m_btnSave = new QPushButton(QStringLiteral("保存设置"), panel->body());
    m_btnSave->setObjectName("SolidBtn");
    foot->addStretch();
    foot->addWidget(m_btnReset);
    foot->addWidget(m_btnSave);
    bodyLayout->addLayout(foot);

    connect(m_btnSave, &QPushButton::clicked, this, &SettingsView::onSave);
    connect(m_btnReset, &QPushButton::clicked, this, &SettingsView::onReset);
    if (auto *themeCombo = qobject_cast<QComboBox *>(m_editors.value("system_config/theme"))) {
        connect(themeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
                this, &SettingsView::onThemePreview);
    }

    parentLayout->addWidget(panel);
}

/// 构建「用户管理」页：右上「+ 添加用户」按钮 + 用户行列表容器。
QWidget *SettingsView::buildUserPage()
{
    auto *page = new QWidget(this);
    auto *root = new QVBoxLayout(page);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(14);

    auto *panel = new GlassPanel(QStringLiteral("用户管理"),
                                 QStringLiteral("账号 / 角色 / 最近登录"), page);
    auto *bodyLayout = new QVBoxLayout(panel->body());
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->setSpacing(10);

    auto *toolbar = new QHBoxLayout();
    toolbar->setContentsMargins(0, 0, 0, 0);
    toolbar->addStretch();
    m_btnAddUser = new QPushButton(QStringLiteral("+ 添加用户"), panel->body());
    m_btnAddUser->setObjectName("SolidBtn");
    connect(m_btnAddUser, &QPushButton::clicked, this, &SettingsView::onAddUser);
    toolbar->addWidget(m_btnAddUser, 0, Qt::AlignRight);
    bodyLayout->addLayout(toolbar);

    m_userListLayout = new QVBoxLayout();
    m_userListLayout->setContentsMargins(0, 0, 0, 0);
    m_userListLayout->setSpacing(8);
    bodyLayout->addLayout(m_userListLayout);

    root->addWidget(panel);
    root->addStretch();
    return page;
}

/// 构建「关于」页：从 system_config 表「关于」分类读静态项，两列卡片网格展示。
QWidget *SettingsView::buildAboutPage()
{
    auto *page = new QWidget(this);
    auto *root = new QVBoxLayout(page);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(14);

    auto *panel = new GlassPanel(QStringLiteral("系统信息"),
                                 QStringLiteral("版本 / 环境 / 本地路径"), page);
    auto *grid = new QGridLayout(panel->body());
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(12);

    // 从数据库 system_config 表读取 category='关于' 的静态配置
    const QList<QPair<QString, QString>> items = Settings::instance()->systemConfigByCategory(QStringLiteral("关于"));
    for (int i = 0; i < items.size(); ++i) {
        auto *card = makeCard(panel->body(), QStringLiteral("InfoCard"));
        auto *layout = new QVBoxLayout(card);
        layout->setContentsMargins(14, 12, 14, 12);
        layout->setSpacing(6);
        auto *label = new QLabel(items[i].first, card);
        label->setObjectName("SettingsMutedText");
        auto *value = new QLabel(items[i].second, card);
        value->setObjectName("DiagValue");
        value->setWordWrap(true);
        layout->addWidget(label);
        layout->addWidget(value);
        grid->addWidget(card, i / 2, i % 2);
    }

    root->addWidget(panel);
    root->addStretch();
    return page;
}

/// 从 Settings 读取各设置项（缺省用 meta.defaultValue）并按类型回填编辑器。
void SettingsView::loadValues()
{
    auto *s = Settings::instance();
    for (const auto &meta : defaultSettingMetas()) {
        QWidget *w = m_editors.value(meta.key);
        if (!w) continue;
        const QVariant val = s->value(meta.key, meta.defaultValue);
        if (meta.type == "line" || meta.type == "path")
            qobject_cast<QLineEdit *>(w)->setText(val.toString());
        else if (meta.type == "spin")
            qobject_cast<QSpinBox *>(w)->setValue(val.toInt());
        else if (meta.type == "doublespin")
            qobject_cast<QDoubleSpinBox *>(w)->setValue(val.toDouble());
        else if (meta.type == "combo") {
            auto *combo = qobject_cast<QComboBox *>(w);
            const int idx = combo->findData(val.toString());
            combo->setCurrentIndex(idx >= 0 ? idx : 0);
        } else if (meta.type == "check")
            qobject_cast<QCheckBox *>(w)->setChecked(val.toBool());
    }
}

/// 把各编辑器当前值写回 Settings；随后发 themeChanged 并同步 system_config 到数据库。
void SettingsView::saveValues()
{
    auto *s = Settings::instance();
    for (const auto &meta : defaultSettingMetas()) {
        QWidget *w = m_editors.value(meta.key);
        if (!w) continue;
        if (meta.type == "line" || meta.type == "path")
            s->setValue(meta.key, qobject_cast<QLineEdit *>(w)->text().trimmed());
        else if (meta.type == "spin")
            s->setValue(meta.key, qobject_cast<QSpinBox *>(w)->value());
        else if (meta.type == "doublespin")
            s->setValue(meta.key, qobject_cast<QDoubleSpinBox *>(w)->value());
        else if (meta.type == "combo") {
            auto *combo = qobject_cast<QComboBox *>(w);
            s->setValue(meta.key, combo->currentData().toString());
        } else if (meta.type == "check")
            s->setValue(meta.key, qobject_cast<QCheckBox *>(w)->isChecked());
    }

    if (auto *themeCombo = qobject_cast<QComboBox *>(m_editors.value("system_config/theme")))
        emit themeChanged(themeCombo->currentData().toString());

    // 将 system_config 相关配置同步回数据库
    Settings::instance()->syncSystemConfigToDb();
}

/**
 * @brief 重建用户列表：清空旧行后按 AuthService::allUsers() 逐行生成
 *        （头像/名称/角色徽标/编辑/删除），内置 admin 禁编辑删除，
 *        删除前校验当前用户与末位管理员保护。
 */
void SettingsView::refreshUsers()
{
    if (!m_userListLayout) return;
    while (QLayoutItem *item = m_userListLayout->takeAt(0)) {
        if (QWidget *widget = item->widget())
            widget->deleteLater();
        delete item;
    }

    const QList<User> users = AuthService::instance()->allUsers();
    if (users.isEmpty()) {
        auto *empty = makeSubtleText(QStringLiteral("暂无用户，请添加管理员或操作员账号。"), this);
        m_userListLayout->addWidget(empty);
        return;
    }

    int adminCount = 0;
    for (const User &u : users) {
        if (u.userRole() == UserRole::Administrator) ++adminCount;
    }

    for (const User &u : users) {
        auto *row = makeCard(this, QStringLiteral("UserRow"));
        auto *layout = new QHBoxLayout(row);
        layout->setContentsMargins(12, 10, 12, 10);
        layout->setSpacing(12);

        auto *avatar = new QLabel(userInitial(u), row);
        avatar->setObjectName("UserAvatar");
        avatar->setAlignment(Qt::AlignCenter);
        avatar->setFixedSize(36, 36);

        auto *info = new QVBoxLayout();
        info->setSpacing(3);
        auto *name = new QLabel(u.displayName.isEmpty() ? u.username : u.displayName, row);
        name->setObjectName("SettingsItemTitle");
        auto *detail = makeSubtleText(QStringLiteral("%1@jdqjy · 最近登录 %2")
                                      .arg(u.username, u.lastLogin.isEmpty() ? QStringLiteral("—") : u.lastLogin),
                                      row);
        info->addWidget(name);
        info->addWidget(detail);

        auto *role = makeBadge(
            roleText(u.role),
            u.userRole() == UserRole::Administrator ? "online" : "info",
            row);
        const bool builtInAdmin = (u.username == QStringLiteral("admin"));
        auto *edit = new QPushButton(QStringLiteral("编辑"), row);
        edit->setObjectName("GhostBtn");
        edit->setFixedWidth(64);
        edit->setEnabled(!builtInAdmin);
        edit->setToolTip(builtInAdmin
            ? QStringLiteral("内置 admin 账号不可修改")
            : QStringLiteral("编辑用户"));
        connect(edit, &QPushButton::clicked, this, [this, u]() {
            editUser(u);
        });

        auto *remove = new QPushButton(QStringLiteral("删除"), row);
        remove->setObjectName("GhostBtn");
        remove->setFixedWidth(64);
        remove->setEnabled(!builtInAdmin);
        remove->setToolTip(builtInAdmin
            ? QStringLiteral("内置 admin 账号不可删除")
            : QStringLiteral("删除用户"));
        connect(remove, &QPushButton::clicked, this, [this, u, adminCount]() {
            if (u.username == QStringLiteral("admin")) {
                QMessageBox::information(this, QStringLiteral("用户管理"),
                                         QStringLiteral("内置 admin 账号不能删除。"));
                return;
            }
            if (AuthService::instance()->currentUser().userId == u.userId) {
                QMessageBox::information(this, QStringLiteral("用户管理"),
                                         QStringLiteral("不能删除当前登录用户。"));
                return;
            }
            if (u.userRole() == UserRole::Administrator && adminCount <= 1) {
                QMessageBox::warning(this, QStringLiteral("用户管理"),
                                     QStringLiteral("至少需要保留一个管理员账号。"));
                return;
            }
            if (QMessageBox::question(this, QStringLiteral("删除用户"),
                                      QStringLiteral("确认删除用户「%1」？").arg(u.username))
                != QMessageBox::Yes) {
                return;
            }
            if (!AuthService::instance()->deleteUser(u.userId)) {
                QMessageBox::warning(this, QStringLiteral("用户管理"),
                                     QStringLiteral("删除失败，请检查数据库状态。"));
                return;
            }
            refreshUsers();
            notifyInfo(QStringLiteral("用户已删除。"));
        });

        layout->addWidget(avatar);
        layout->addLayout(info, 1);
        layout->addWidget(role);
        layout->addWidget(edit);
        layout->addWidget(remove);
        m_userListLayout->addWidget(row);
    }
    m_userListLayout->addStretch();
}

/// 「保存设置」槽：落盘所有设置项，发 settingsChanged 并提示成功。
void SettingsView::onSave()
{
    saveValues();
    emit settingsChanged();
    notifyInfo(QStringLiteral("设置已保存。"));
}

/// 「重置」槽：从 INI 重新加载当前值并提示。
void SettingsView::onReset()
{
    loadValues();
    notifyInfo(QStringLiteral("已从配置文件重新加载。"));
}

/// 「浏览」槽：按按钮携带的 settingKey 找到对应输入框，键名含 Dir/dir 选目录否则选文件。
void SettingsView::onBrowsePath()
{
    auto *btn = qobject_cast<QPushButton *>(sender());
    if (!btn) return;
    const QString key = btn->property("settingKey").toString();
    auto *edit = qobject_cast<QLineEdit *>(m_editors.value(key));
    if (!edit) return;

    const QString path = key.contains("Dir") || key.contains("dir")
        ? QFileDialog::getExistingDirectory(this, QStringLiteral("选择目录"), edit->text())
        : QFileDialog::getOpenFileName(this, QStringLiteral("选择文件"), edit->text());
    if (!path.isEmpty())
        edit->setText(path);
}

/// 主题预览槽：下拉变化时立即经 ThemeManager 应用主题（不写配置）。
void SettingsView::onThemePreview(int)
{
    auto *themeCombo = qobject_cast<QComboBox *>(m_editors.value("system_config/theme"));
    if (!themeCombo) return;
    ThemeManager::instance()->loadTheme(themeCombo->currentData().toString());
}

/// 导航切换槽：切到对应内容页并顺带刷新用户列表。
void SettingsView::onSectionChanged(int index)
{
    if (!m_contentStack) return;
    m_contentStack->setCurrentIndex(index);
    refreshUsers();
}

/**
 * @brief 弹出「编辑用户」对话框：账号只读，可改显示名/新密码（留空不改）/角色；
 *        内置 admin 拒绝编辑，保存后刷新列表。
 * @param user 待编辑用户
 */
void SettingsView::editUser(const User &user)
{
    if (user.username == QStringLiteral("admin")) {
        QMessageBox::information(this, QStringLiteral("用户管理"),
                                 QStringLiteral("内置 admin 账号不能修改。"));
        return;
    }

    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("编辑用户"));
    auto *layout = new QVBoxLayout(&dialog);
    layout->setSpacing(12);

    auto *username = new QLineEdit(&dialog);
    username->setText(user.username);
    username->setReadOnly(true);
    username->setPlaceholderText(QStringLiteral("登录账号"));

    auto *displayName = new QLineEdit(&dialog);
    displayName->setText(user.displayName);
    displayName->setPlaceholderText(QStringLiteral("显示名称"));

    auto *password = new QLineEdit(&dialog);
    password->setPlaceholderText(QStringLiteral("新密码，留空则不修改"));
    password->setEchoMode(QLineEdit::Password);

    auto *role = new QComboBox(&dialog);
    role->addItem(QStringLiteral("操作员"), "operator");
    role->addItem(QStringLiteral("管理员"), "admin");
    const int roleIndex = role->findData(user.role);
    role->setCurrentIndex(roleIndex >= 0 ? roleIndex : 0);

    layout->addWidget(username);
    layout->addWidget(displayName);
    layout->addWidget(password);
    layout->addWidget(role);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel | QDialogButtonBox::Ok, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("保存"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    if (dialog.exec() != QDialog::Accepted)
        return;

    const QString newPassword = password->text();
    if (!newPassword.isEmpty() && newPassword.size() < 6) {
        QMessageBox::warning(this, QStringLiteral("编辑用户"),
                             QStringLiteral("新密码至少 6 位；不修改密码请留空。"));
        return;
    }

    const QString name = displayName->text().trimmed().isEmpty()
        ? user.username
        : displayName->text().trimmed();
    if (!AuthService::instance()->updateUser(user.userId, name,
                                             role->currentData().toString(),
                                             newPassword)) {
        QMessageBox::warning(this, QStringLiteral("编辑用户"),
                             QStringLiteral("保存失败，admin 账号不可修改或数据库状态异常。"));
        return;
    }

    refreshUsers();
    notifyInfo(QStringLiteral("用户已更新。"));
}

/// 「+ 添加用户」槽：弹对话框录入账号/显示名/初始密码/角色，校验后创建并刷新列表。
void SettingsView::onAddUser()
{
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("添加用户"));
    auto *layout = new QVBoxLayout(&dialog);
    layout->setSpacing(12);

    auto *username = new QLineEdit(&dialog);
    username->setPlaceholderText(QStringLiteral("登录账号"));
    auto *displayName = new QLineEdit(&dialog);
    displayName->setPlaceholderText(QStringLiteral("显示名称"));
    auto *password = new QLineEdit(&dialog);
    password->setPlaceholderText(QStringLiteral("初始密码，至少 6 位"));
    password->setEchoMode(QLineEdit::Password);
    auto *role = new QComboBox(&dialog);
    role->addItem(QStringLiteral("操作员"), "operator");
    role->addItem(QStringLiteral("管理员"), "admin");

    layout->addWidget(username);
    layout->addWidget(displayName);
    layout->addWidget(password);
    layout->addWidget(role);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel | QDialogButtonBox::Ok, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("添加"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    if (dialog.exec() != QDialog::Accepted)
        return;

    if (username->text().trimmed().isEmpty() || password->text().size() < 6) {
        QMessageBox::warning(this, QStringLiteral("添加用户"),
                             QStringLiteral("账号不能为空，密码至少 6 位。"));
        return;
    }

    const QString name = displayName->text().trimmed().isEmpty()
        ? username->text().trimmed()
        : displayName->text().trimmed();
    if (!AuthService::instance()->createUser(username->text(), password->text(), name,
                                             role->currentData().toString())) {
        QMessageBox::warning(this, QStringLiteral("添加用户"),
                             QStringLiteral("添加失败，账号可能已存在。"));
        return;
    }

    refreshUsers();
    notifyInfo(QStringLiteral("用户已添加。"));
}

/// 弹出信息提示框（标题「系统设置」）。
void SettingsView::notifyInfo(const QString &text)
{
    QMessageBox::information(this, QStringLiteral("系统设置"), text);
}

/// 弹出警告提示框（标题「系统设置」）。
void SettingsView::notifyWarn(const QString &text)
{
    QMessageBox::warning(this, QStringLiteral("系统设置"), text);
}
