/**
 * @file SettingsView.cpp
 * @brief UIv3 风格系统管理页：系统配置、用户管理与系统信息。
 */
#include "SettingsView.h"
#include "persist/Repository/UserRepo.h"
#include "persist/Repository/SystemConfigRepo.h"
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

QLabel *makeSectionTitle(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName("SettingsSectionTitle");
    return label;
}

QLabel *makeSubtleText(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName("SettingsMutedText");
    label->setWordWrap(true);
    return label;
}

QLabel *makeBadge(const QString &text, const QString &kind, QWidget *parent)
{
    auto *badge = new QLabel(text, parent);
    badge->setObjectName("SettingsBadge");
    badge->setProperty("kind", kind);
    return badge;
}

QFrame *makeCard(QWidget *parent, const QString &objectName = QStringLiteral("SettingsCard"))
{
    auto *card = new QFrame(parent);
    card->setObjectName(objectName);
    card->setFrameShape(QFrame::NoFrame);
    return card;
}

QString roleText(const QString &role)
{
    return role == "admin" ? QStringLiteral("管理员") : QStringLiteral("操作员");
}

QString userInitial(const User &user)
{
    const QString source = !user.displayName.isEmpty() ? user.displayName : user.username;
    return source.left(1).toUpper();
}

bool canViewSystemSettings()
{
    return AuthService::instance()->currentUser().role == QStringLiteral("admin");
}
}

SettingsView::SettingsView(QWidget *parent)
    : QWidget(parent)
{
    buildUi();
    loadValues();
    refreshUsers();
}

void SettingsView::reload()
{
    loadValues();
    refreshUsers();
}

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

    if (canViewSystemSettings())
        addNavPage(QStringLiteral(":/icons/nav-config.svg"), QStringLiteral("系统设置"), buildConfigPage());
    addNavPage(QStringLiteral(":/icons/nav-users.svg"), QStringLiteral("用户管理"), buildUserPage());
    addNavPage(QStringLiteral(":/icons/nav-about.svg"), QStringLiteral("关于"), buildAboutPage());

    navLayout->addStretch();

    grid->addWidget(navPanel);
    grid->addWidget(m_contentStack, 1);
    root->addLayout(grid, 1);

    if (!m_navButtons.isEmpty())
        m_navButtons.first()->setChecked(true);
}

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

void SettingsView::buildSettingForm(QVBoxLayout *parentLayout, QWidget *parent)
{
    auto *panel = new GlassPanel(QStringLiteral("运行配置"), QString(), parent);
    auto *bodyLayout = new QVBoxLayout(panel->body());
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->setSpacing(14);

    QMap<QString, QList<SettingMeta>> groups;
    for (const auto &meta : defaultSettingMetas())
        groups[meta.group].append(meta);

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

            if (!editor) continue;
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
    const QList<QPair<QString, QString>> items = SystemConfigRepo::instance()->findByCategory("关于");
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

void SettingsView::refreshUsers()
{
    if (!m_userListLayout) return;
    while (QLayoutItem *item = m_userListLayout->takeAt(0)) {
        if (QWidget *widget = item->widget())
            widget->deleteLater();
        delete item;
    }

    const QList<User> users = UserRepo::instance()->findAll();
    if (users.isEmpty()) {
        auto *empty = makeSubtleText(QStringLiteral("暂无用户，请添加管理员或操作员账号。"), this);
        m_userListLayout->addWidget(empty);
        return;
    }

    int adminCount = 0;
    for (const User &u : users) {
        if (u.role == "admin") ++adminCount;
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

        auto *role = makeBadge(roleText(u.role), u.role == "admin" ? "online" : "info", row);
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
            if (u.role == "admin" && adminCount <= 1) {
                QMessageBox::warning(this, QStringLiteral("用户管理"),
                                     QStringLiteral("至少需要保留一个管理员账号。"));
                return;
            }
            if (QMessageBox::question(this, QStringLiteral("删除用户"),
                                      QStringLiteral("确认删除用户「%1」？").arg(u.username))
                != QMessageBox::Yes) {
                return;
            }
            if (!UserRepo::instance()->deleteUser(u.userId)) {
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

void SettingsView::onSave()
{
    saveValues();
    emit settingsChanged();
    notifyInfo(QStringLiteral("设置已保存。"));
}

void SettingsView::onReset()
{
    loadValues();
    notifyInfo(QStringLiteral("已从配置文件重新加载。"));
}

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

void SettingsView::onThemePreview(int)
{
    auto *themeCombo = qobject_cast<QComboBox *>(m_editors.value("system_config/theme"));
    if (!themeCombo) return;
    ThemeManager::instance()->loadTheme(themeCombo->currentData().toString());
}

void SettingsView::onSectionChanged(int index)
{
    if (!m_contentStack) return;
    m_contentStack->setCurrentIndex(index);
    refreshUsers();
}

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
    if (!UserRepo::instance()->updateUser(user.userId, name,
                                          role->currentData().toString(),
                                          newPassword)) {
        QMessageBox::warning(this, QStringLiteral("编辑用户"),
                             QStringLiteral("保存失败，admin 账号不可修改或数据库状态异常。"));
        return;
    }

    refreshUsers();
    notifyInfo(QStringLiteral("用户已更新。"));
}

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
    if (!UserRepo::instance()->createUser(username->text(), password->text(), name,
                                          role->currentData().toString())) {
        QMessageBox::warning(this, QStringLiteral("添加用户"),
                             QStringLiteral("添加失败，账号可能已存在。"));
        return;
    }

    refreshUsers();
    notifyInfo(QStringLiteral("用户已添加。"));
}

void SettingsView::notifyInfo(const QString &text)
{
    QMessageBox::information(this, QStringLiteral("系统设置"), text);
}

void SettingsView::notifyWarn(const QString &text)
{
    QMessageBox::warning(this, QStringLiteral("系统设置"), text);
}
