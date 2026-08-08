/**
 * @file DeviceManageView.cpp
 * @brief DeviceManageView 实现：连接状态卡 + 网络配置面板。
 */
#include "DeviceManageView.h"
#include "comm/DeviceConnectionService.h"
#include "ui/widget/GlassPanel.h"
#include "util/Settings.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QLabel>
#include <QSpinBox>
#include <QPushButton>
#include <QTimer>

DeviceManageView::DeviceManageView(DeviceConnectionService *connection, QWidget *parent)
    : QWidget(parent), m_connection(connection)
{
    buildUi();
    if (m_connection) {
        connect(m_connection, &DeviceConnectionService::connectionStateChanged,
                this, &DeviceManageView::onConnectionStateChanged);
        connect(m_connection, &DeviceConnectionService::errorOccurred,
                this, &DeviceManageView::onErrorOccurred);
        /* 监听成功和客户端连接成功是两个不同状态，分别显示。 */
        connect(m_connection, &DeviceConnectionService::tcpServerStateChanged,
                this, &DeviceManageView::onTcpServerStateChanged);
        // 初次同步当前状态
        onConnectionStateChanged(m_connection->isConnected());
    }
    m_uptimeTimer = new QTimer(this);
    connect(m_uptimeTimer, &QTimer::timeout, this, &DeviceManageView::tick);
    m_uptimeTimer->start(1000);
}

// 行内 key/value 标签的小辅助
static QLabel *kv(QGridLayout *g, int row, const QString &k, const QString &initial,
                  const QString &valueObjName, QWidget *parent)
{
    auto *kl = new QLabel(k, parent);
    kl->setStyleSheet("color:#8ea6c7; font-size:11px;");
    auto *vl = new QLabel(initial, parent);
    vl->setObjectName(valueObjName);
    vl->setStyleSheet("font-size:13px; font-family:'JetBrains Mono';");
    g->addWidget(kl, row, 0);
    g->addWidget(vl, row, 1);
    return vl;
}

void DeviceManageView::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(16, 12, 16, 12);
    root->setSpacing(12);

    // 标题
    auto *col = new QVBoxLayout();
    col->setSpacing(2);
    auto *h1 = new QLabel("设备管理", this);
    h1->setObjectName("HeadlineH1");
    auto *h1p = new QLabel("Qt监听TCP端口，等待嵌入式客户端主动连接", this);
    h1p->setObjectName("HeadlineP");
    col->addWidget(h1); col->addWidget(h1p);
    root->addLayout(col);

    // 主体：左状态卡 + 右配置卡
    auto *cards = new QHBoxLayout();
    cards->setSpacing(12);

    // ── 状态卡 ──
    auto *statusPanel = new GlassPanel("当前连接状态", "实时", this);
    auto *sb = new QVBoxLayout(statusPanel->body());
    sb->setContentsMargins(0, 0, 0, 0);
    sb->setSpacing(8);
    auto *grid = new QGridLayout();
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(10);
    grid->setColumnStretch(1, 1);
    m_lblState    = kv(grid, 0, "状态",       "未连接",   "ValueDim",  statusPanel->body());
    m_lblEndpoint = kv(grid, 1, "端点",       "—",       "ValueCyan", statusPanel->body());
    m_lblUptime   = kv(grid, 2, "在线时长",   "—",       "ValueLime", statusPanel->body());
    m_lblErr      = kv(grid, 3, "最近错误",   "—",       "ValueRed",  statusPanel->body());
    sb->addLayout(grid);
    sb->addStretch();
    cards->addWidget(statusPanel, 1);

    // ── 配置卡 ──
    auto *cfgPanel = new GlassPanel("服务端配置", "TCP监听 / 单设备连接", this);
    auto *cb = new QVBoxLayout(cfgPanel->body());
    cb->setContentsMargins(0, 0, 0, 0);
    cb->setSpacing(10);

    auto *cfgGrid = new QGridLayout();
    cfgGrid->setHorizontalSpacing(8);
    cfgGrid->setVerticalSpacing(10);
    auto mkLabel = [&](const QString &t) {
        auto *l = new QLabel(t, cfgPanel->body());
        l->setStyleSheet("color:#8ea6c7; font-size:11px;");
        return l;
    };

    m_portEdit = new QSpinBox(cfgPanel->body());
    m_portEdit->setRange(1, 65535);
    m_portEdit->setValue(Settings::instance()->value("device/port", 6000).toInt());

    /* 服务端绑定全部IPv4网卡，界面只需要配置监听端口。 */
    cfgGrid->addWidget(mkLabel("监听地址"), 0, 0);
    cfgGrid->addWidget(new QLabel(QStringLiteral("0.0.0.0"), cfgPanel->body()), 0, 1);
    cfgGrid->addWidget(mkLabel("监听端口"), 1, 0);
    cfgGrid->addWidget(m_portEdit, 1, 1);
    cb->addLayout(cfgGrid);

    auto *btnRow = new QHBoxLayout();
    m_btnConnect    = new QPushButton("开始监听", cfgPanel->body());
    m_btnConnect->setObjectName("SolidBtn");
    m_btnDisconnect = new QPushButton("停止监听", cfgPanel->body());
    m_btnDisconnect->setObjectName("DangerBtn");
    btnRow->addWidget(m_btnConnect);
    btnRow->addWidget(m_btnDisconnect);
    btnRow->addStretch();
    cb->addLayout(btnRow);

    auto *hint = new QLabel(
        "上位机网卡设置为192.168.111.100/24后开始监听6000端口；"
        "嵌入式192.168.111.30会自动连接。基础联调阶段不发送心跳和测试命令。",
        cfgPanel->body());
    hint->setStyleSheet("color:#8ea6c7; font-size:11px;");
    hint->setWordWrap(true);
    cb->addWidget(hint);
    cb->addStretch();
    cards->addWidget(cfgPanel, 1);

    root->addLayout(cards, 1);

    connect(m_btnConnect,    &QPushButton::clicked, this, &DeviceManageView::onConnectClicked);
    connect(m_btnDisconnect, &QPushButton::clicked, this, &DeviceManageView::onDisconnectClicked);
}

void DeviceManageView::onConnectClicked()
{
    if (!m_connection) return;
    quint16 port = static_cast<quint16>(m_portEdit->value());
    Settings::instance()->setValue("device/port", port);
    /* 这里只启动监听，连接成功要等待嵌入式TCP客户端接入。 */
    m_connection->startTcpServer(port);
}

void DeviceManageView::onDisconnectClicked()
{
    if (m_connection) m_connection->stop();
}

void DeviceManageView::onTcpServerStateChanged(bool listening, quint16 port)
{
    /* 保存监听状态，供连接状态卡区分“未启动”和“等待设备”。 */
    m_listening = listening;
    /* 服务端启动成功时同步显示实际端口。 */
    if (listening && port != 0U)
        m_portEdit->setValue(port);
    /* 监听变化后立即刷新卡片和按钮。 */
    refreshStatusCard(m_connection != nullptr && m_connection->isConnected());
}

void DeviceManageView::onConnectionStateChanged(bool connected)
{
    if (connected) {
        m_connectedAt = QDateTime::currentDateTime();
        m_lblErr->setText("—");
    }
    refreshStatusCard(connected);
}

void DeviceManageView::onErrorOccurred(const QString &msg)
{
    m_lblErr->setText(msg);
}

void DeviceManageView::refreshStatusCard(bool connected)
{
    /* 已连接、等待客户端和未监听使用三种明确状态。 */
    m_lblState->setText(connected ? "● 设备已连接"
                                  : (m_listening ? "● 等待设备连接" : "● 未监听"));
    m_lblState->setStyleSheet(connected
        ? "color:#67f7b1; font-size:13px; font-family:'JetBrains Mono';"
        : (m_listening
            ? "color:#54d8ff; font-size:13px; font-family:'JetBrains Mono';"
            : "color:#ff5378; font-size:13px; font-family:'JetBrains Mono';"));
    /* 监听启动后始终展示Qt服务端端点。 */
    m_lblEndpoint->setText(m_listening
        ? QString("0.0.0.0 : %1").arg(m_portEdit->value())
        : "—");
    /* 监听期间不能重复绑定端口，停止按钮同时关闭客户端。 */
    m_btnConnect->setEnabled(!m_listening);
    m_btnDisconnect->setEnabled(m_listening);
    m_portEdit->setEnabled(!m_listening);
}

void DeviceManageView::tick()
{
    if (m_connection && m_connection->isConnected() && m_connectedAt.isValid()) {
        qint64 secs = m_connectedAt.secsTo(QDateTime::currentDateTime());
        int h = secs / 3600;
        int m = (secs % 3600) / 60;
        int s = secs % 60;
        m_lblUptime->setText(QString::asprintf("%02d:%02d:%02d", h, m, s));
    } else {
        m_lblUptime->setText("—");
    }
}
