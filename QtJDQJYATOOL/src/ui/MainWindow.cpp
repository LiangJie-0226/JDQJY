/** @file MainWindow.cpp @brief 通道波形工具主窗口实现 */
#include "MainWindow.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QFileDialog>
#include <QFrame>
#include <QGraphicsLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QRubberBand>
#include <QStatusBar>
#include <QStyle>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace
{
/** 16通道固定配色（曲线/色标一致，参考WSRTT客户端调色）。 */
const QColor kChannelColors[16] = {
    QColor("#00A8E8"), QColor("#E53935"), QColor("#43A047"), QColor("#FDD835"),
    QColor("#8E24AA"), QColor("#F57C00"), QColor("#1E88E5"), QColor("#9E9E9E"),
    QColor("#00897B"), QColor("#D81B60"), QColor("#0288D1"), QColor("#6D4C41"),
    QColor("#7CB342"), QColor("#5E35B1"), QColor("#039BE5"), QColor("#F4511E"),
};

/** 拖框判定为单击的最大位移（像素）。 */
constexpr double kClickMaxShiftPx = 5.0;
/** 滚轮/框选的时间轴宽度钳位：50ms~10分钟。 */
constexpr double kMinSpanMs = 50.0;
constexpr double kMaxSpanMs = 600000.0;
/** 滚轮每格缩放因子。 */
constexpr double kWheelFactor = 1.25;
} // namespace

ChartView::ChartView(QWidget *parent)
    : QChartView(parent)
{
    setRenderHint(QPainter::Antialiasing);
    m_rubber = new QRubberBand(QRubberBand::Rectangle, viewport());
}

ChartView::ChartView(QChart *chart, QWidget *parent)
    : QChartView(chart, parent)
{
    setRenderHint(QPainter::Antialiasing);
    m_rubber = new QRubberBand(QRubberBand::Rectangle, viewport());
}

void ChartView::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_leftPressed = true;
        m_pressPos = event->position();
        m_rubber->setGeometry(QRect(m_pressPos.toPoint(), QSize(0, 0)));
        m_rubber->show();
    } else if (event->button() == Qt::MiddleButton) {
        m_midPressed = true;
        m_lastMidPos = event->position();
    }
    QChartView::mousePressEvent(event);
}

void ChartView::mouseMoveEvent(QMouseEvent *event)
{
    if (m_leftPressed) {
        m_rubber->setGeometry(
            QRect(m_pressPos.toPoint(), event->position().toPoint()).normalized());
    }
    if (m_midPressed) {
        const QPointF delta = event->position() - m_lastMidPos;
        m_lastMidPos = event->position();
        if (!delta.isNull()) {
            emit panDelta(delta);
        }
    }
    QChartView::mouseMoveEvent(event);
}

void ChartView::mouseReleaseEvent(QMouseEvent *event)
{
    if ((event->button() == Qt::LeftButton) && m_leftPressed) {
        m_leftPressed = false;
        m_rubber->hide();
        const QPointF pos = event->position();
        if ((pos - m_pressPos).manhattanLength() < kClickMaxShiftPx) {
            emit chartClicked(pos);
        } else {
            emit rubberBandZoom(m_pressPos, pos);
        }
    } else if (event->button() == Qt::MiddleButton) {
        m_midPressed = false;
    }
    QChartView::mouseReleaseEvent(event);
}

void ChartView::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        emit doubleClicked();
    }
    QChartView::mouseDoubleClickEvent(event);
}

void ChartView::wheelEvent(QWheelEvent *event)
{
    const int steps = event->angleDelta().y() / 120;
    if (steps != 0) {
        emit wheelZoom(event->position(), steps);
    }
    /* 不调用基类：Qt Charts无内置滚轮行为，自行处理避免歧义。 */
}

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    for (auto *&series : m_series) {
        series = nullptr;
    }
    for (auto *&box : m_channelBoxes) {
        box = nullptr;
    }

    m_server = new ToolServer(this);
    m_service = new WaveformService(this);
    m_service->attachServer(m_server);
    connect(m_service, &WaveformService::connectionChanged,
            this, &MainWindow::onConnectionChanged);
    connect(m_service, &WaveformService::deviceStatusChanged,
            this, &MainWindow::onDeviceStatus);
    connect(m_service, &WaveformService::eventMessage,
            this, [this](const QString &message) { addMessage(message); });

    buildUi();

    if (!m_server->startListen(6000)) {
        addMessage(QStringLiteral("6000端口监听失败：请检查端口占用"));
    } else {
        addMessage(QStringLiteral("已在0.0.0.0:6000监听，等待下位机连接"));
    }

    m_refreshTimer = new QTimer(this);
    connect(m_refreshTimer, &QTimer::timeout, this, &MainWindow::onRefresh);
    m_refreshTimer->start(200);
}

void MainWindow::buildUi()
{
    setWindowTitle(QStringLiteral("QtJDQJYATOOL - 16通道波形校准工具"));
    resize(1280, 800);

    auto *central = new QWidget(this);
    auto *rootLayout = new QVBoxLayout(central);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    /* 1. 顶部深青标题栏：标题 + 唯一状态指示（状态点+文案）。 */
    auto *topBar = new QFrame(central);
    topBar->setObjectName(QStringLiteral("topBar"));
    topBar->setFixedHeight(56);
    auto *topLayout = new QHBoxLayout(topBar);
    topLayout->setContentsMargins(18, 8, 18, 8);
    auto *titleLabel = new QLabel(
        QStringLiteral("继电器智能校验装置 · 16通道波形校准工具"), topBar);
    titleLabel->setObjectName(QStringLiteral("titleLabel"));
    m_statusDot = new QLabel(QStringLiteral("\xE2\x97\x8F"), topBar);
    m_statusDot->setStyleSheet(
        QStringLiteral("color:#8FA6AA;font-size:16px;background:transparent;"));
    m_topStatusLabel = new QLabel(QStringLiteral("未连接"), topBar);
    m_topStatusLabel->setObjectName(QStringLiteral("topStatus"));
    topLayout->addWidget(titleLabel);
    topLayout->addStretch();
    topLayout->addWidget(m_statusDot);
    topLayout->addWidget(m_topStatusLabel);

    /* 2. 通道与控制行（两行避免1280宽度下右侧控件截断）。 */
    m_channelRow = new QWidget(central);
    m_channelRow->setObjectName(QStringLiteral("channelRow"));
    auto *rowLayout = new QVBoxLayout(m_channelRow);
    rowLayout->setContentsMargins(14, 6, 14, 6);
    rowLayout->setSpacing(4);
    auto *checkLayout = new QHBoxLayout();
    checkLayout->setSpacing(6);
    for (int ch = 0; ch < 16; ++ch) {
        auto *box = new QCheckBox(QStringLiteral("CH%1").arg(ch + 1),
                                  m_channelRow);
        box->setStyleSheet(
            QStringLiteral("QCheckBox{color:%1;font-weight:600;}"
                           "QCheckBox::indicator{width:12px;height:12px;"
                           "border:2px solid %1;border-radius:3px;}"
                           "QCheckBox::indicator:checked{background:%1;}")
                .arg(kChannelColors[ch].name()));
        if (ch == 0) {
            box->setChecked(true); /* 默认仅CH1，参考截图电压1默认勾选。 */
        }
        connect(box, &QCheckBox::toggled, this, &MainWindow::onChannelToggled);
        m_channelBoxes[ch] = box;
        checkLayout->addWidget(box);
    }
    checkLayout->addStretch();
    auto *allOnButton = new QPushButton(QStringLiteral("全选"), m_channelRow);
    auto *allOffButton = new QPushButton(QStringLiteral("全不选"), m_channelRow);
    connect(allOnButton, &QPushButton::clicked, this, [this]() {
        for (auto *box : m_channelBoxes) {
            box->setChecked(true);
        }
    });
    connect(allOffButton, &QPushButton::clicked, this, [this]() {
        for (auto *box : m_channelBoxes) {
            box->setChecked(false);
        }
    });
    checkLayout->addWidget(allOnButton);
    checkLayout->addWidget(allOffButton);

    auto *controlLayout = new QHBoxLayout();
    controlLayout->setSpacing(8);
    controlLayout->addStretch();
    controlLayout->addWidget(new QLabel(QStringLiteral("采样率"), m_channelRow));
    m_rateBox = new QComboBox(m_channelRow);
    m_rateBox->addItems({QStringLiteral("100 Hz"), QStringLiteral("200 Hz"),
                         QStringLiteral("500 Hz"), QStringLiteral("1000 Hz"),
                         QStringLiteral("2000 Hz"), QStringLiteral("5000 Hz"),
                         QStringLiteral("6592 Hz(全速)")});
    m_rateBox->setCurrentIndex(3);
    controlLayout->addWidget(m_rateBox);
    controlLayout->addWidget(new QLabel(QStringLiteral("精度"), m_channelRow));
    m_modeBox = new QComboBox(m_channelRow);
    m_modeBox->addItems({QStringLiteral("int16 (mV)"),
                         QStringLiteral("int24 (原码)")});
    controlLayout->addWidget(m_modeBox);
    m_pauseButton = new QPushButton(QStringLiteral("暂停"), m_channelRow);
    m_pauseButton->setCheckable(true);
    connect(m_pauseButton, &QPushButton::toggled,
            this, &MainWindow::onPauseToggled);
    controlLayout->addWidget(m_pauseButton);
    auto *saveButton = new QPushButton(QStringLiteral("保存CSV"), m_channelRow);
    connect(saveButton, &QPushButton::clicked, this, &MainWindow::onSaveClicked);
    controlLayout->addWidget(saveButton);
    auto *clearButton = new QPushButton(QStringLiteral("清空缓存"), m_channelRow);
    connect(clearButton, &QPushButton::clicked, this, &MainWindow::onClearClicked);
    controlLayout->addWidget(clearButton);
    rowLayout->addLayout(checkLayout);
    rowLayout->addLayout(controlLayout);

    /* 3. 波形图区：单图 + 左上统计表 + 右上提示信息面板。 */
    m_chart = new QChart();
    m_chart->legend()->hide();
    m_chart->layout()->setContentsMargins(4, 4, 4, 4);
    m_chart->setBackgroundBrush(QBrush(Qt::white));
    m_axisX = new QDateTimeAxis;
    m_axisX->setFormat(QStringLiteral("hh:mm:ss.zzz"));
    m_axisX->setTitleText(QStringLiteral("时间"));
    {
        const QDateTime now = QDateTime::currentDateTime();
        m_axisX->setRange(now.addMSecs(-qint64(kWindowMs)), now);
    }
    m_axisY = new QValueAxis;
    m_axisY->setRange(-10.0, 10.0);
    m_axisY->setLabelFormat(QStringLiteral("%.4f"));
    m_axisY->setTitleText(QStringLiteral("电压 (V)"));
    m_chart->addAxis(m_axisX, Qt::AlignBottom);
    m_chart->addAxis(m_axisY, Qt::AlignLeft);
    for (int ch = 0; ch < 16; ++ch) {
        m_series[ch] = new QLineSeries;
        m_series[ch]->setColor(kChannelColors[ch]);
        m_chart->addSeries(m_series[ch]);
        m_series[ch]->attachAxis(m_axisX);
        m_series[ch]->attachAxis(m_axisY);
    }
    m_cursor1 = new QLineSeries;
    m_cursor1->setPen(QPen(QColor("#E53935"), 1, Qt::DashLine));
    m_cursor2 = new QLineSeries;
    m_cursor2->setPen(QPen(QColor("#1E88E5"), 1, Qt::DashLine));
    m_chart->addSeries(m_cursor1);
    m_chart->addSeries(m_cursor2);
    m_cursor1->attachAxis(m_axisX);
    m_cursor1->attachAxis(m_axisY);
    m_cursor2->attachAxis(m_axisX);
    m_cursor2->attachAxis(m_axisY);

    m_view = new ChartView(m_chart);
    m_view->setObjectName(QStringLiteral("chartView"));
    m_view->setMinimumHeight(420);
    connect(m_view, &ChartView::chartClicked, this, &MainWindow::onChartClicked);
    connect(m_view, &ChartView::rubberBandZoom, this, &MainWindow::onRubberZoom);
    connect(m_view, &ChartView::wheelZoom, this, &MainWindow::onWheelZoom);
    connect(m_view, &ChartView::panDelta, this, &MainWindow::onPanDelta);
    connect(m_view, &ChartView::doubleClicked, this, &MainWindow::onDoubleClicked);

    /* 统计表叠加在图表左上角。 */
    m_statsTable = new QTableWidget(m_view);
    m_statsTable->setColumnCount(7);
    m_statsTable->setHorizontalHeaderLabels(
        {QStringLiteral("通道"), QStringLiteral("点1"), QStringLiteral("点2"),
         QStringLiteral("差"), QStringLiteral("最大值"), QStringLiteral("最小值"),
         QStringLiteral("平均值")});
    m_statsTable->horizontalHeader()->setStretchLastSection(true);
    m_statsTable->verticalHeader()->hide();
    m_statsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_statsTable->setSelectionMode(QAbstractItemView::NoSelection);
    m_statsTable->setColumnWidth(0, 70);
    for (int col = 1; col < 7; ++col) {
        m_statsTable->setColumnWidth(col, 92);
    }
    m_statsTable->setFixedWidth(70 + 92 * 6 + 24);
    m_statsTable->setMaximumHeight(210);
    m_statsTable->setStyleSheet(
        QStringLiteral("QTableWidget{background:rgba(255,255,255,228);"
                       "border:1px solid #B0BEC5;font-size:12px;}"
                       "QHeaderView::section{background:#E0E7EA;border:none;"
                       "padding:2px;font-weight:600;}"));

    /* 右上提示信息面板：开关 + 滚动消息。 */
    m_overlayPanel = new QWidget(m_view);
    auto *overlayLayout = new QVBoxLayout(m_overlayPanel);
    overlayLayout->setContentsMargins(0, 0, 0, 0);
    overlayLayout->setSpacing(4);
    auto *overlayChecks = new QHBoxLayout();
    m_messageCheck = new QCheckBox(QStringLiteral("提示信息"), m_overlayPanel);
    m_messageCheck->setChecked(true);
    m_channelRowCheck = new QCheckBox(QStringLiteral("通道"), m_overlayPanel);
    m_channelRowCheck->setChecked(true);
    connect(m_channelRowCheck, &QCheckBox::toggled, m_channelRow,
            &QWidget::setVisible);
    overlayChecks->addStretch();
    overlayChecks->addWidget(m_messageCheck);
    overlayChecks->addWidget(m_channelRowCheck);
    overlayLayout->addLayout(overlayChecks);
    m_messageLabel = new QLabel(m_overlayPanel);
    m_messageLabel->setAlignment(Qt::AlignRight | Qt::AlignTop);
    m_messageLabel->setMaximumWidth(300);
    m_messageLabel->setStyleSheet(
        QStringLiteral("background:rgba(255,255,255,228);"
                       "border:1px solid #B0BEC5;font-size:12px;padding:4px;"));
    overlayLayout->addWidget(m_messageLabel);
    m_overlayPanel->adjustSize();

    auto *chartContainer = new QWidget(central);
    auto *chartLayout = new QVBoxLayout(chartContainer);
    chartLayout->setContentsMargins(0, 0, 0, 0);
    chartLayout->addWidget(m_view);

    rootLayout->addWidget(topBar);
    rootLayout->addWidget(m_channelRow);
    rootLayout->addWidget(chartContainer, 1);
    setCentralWidget(central);

    /* 4. 底部状态栏：技术细节归口（监听/客户端/跟随 | 表版本/收包/丢包）。 */
    m_statusLink = new QLabel(QStringLiteral("监听 6000 · 未连接"));
    m_followLabel = new QLabel(QStringLiteral("跟随中"));
    m_followLabel->setStyleSheet(QStringLiteral("color:#2E9E5B;font-weight:600;"));
    m_statusRight = new QLabel;
    statusBar()->addWidget(m_statusLink);
    statusBar()->addWidget(m_followLabel);
    statusBar()->addPermanentWidget(m_statusRight);

    /* 全局样式：深青标题栏、浅灰分隔与白底图表。 */
    setStyleSheet(QStringLiteral(
        "QMainWindow{background:#F4F6F8;}"
        "QFrame#topBar{background:#11808C;}"
        "QLabel#titleLabel{color:white;font-size:17px;font-weight:600;}"
        "QLabel#topStatus{color:#EAF6F7;font-size:13px;font-weight:600;}"
        "QWidget#channelRow{background:white;border-bottom:1px solid #D7DEE3;}"
        "QPushButton{background:#EAF3F4;border:1px solid #9FBFC4;padding:4px 12px;"
        "border-radius:3px;color:#0E5A62;}"
        "QPushButton:hover{background:#D8EBED;}"
        "QPushButton:checked{background:#11808C;color:white;}"
        "QComboBox{border:1px solid #9FBFC4;padding:2px 6px;background:white;}"
        "QStatusBar{background:#EDF1F3;color:#3D4F55;}"));

    /* 叠加区随图表尺寸重新定位（含窗口缩放）。 */
    m_view->installEventFilter(this);
    QTimer::singleShot(0, this, [this]() {
        positionOverlays();
        addMessage(QStringLiteral("滚轮缩放(以光标为中心)、拖框横向放大、"
                                  "中键拖动平移、双击恢复跟随；"
                                  "单击波形落下游标1/2测量"));
    });
}

void MainWindow::positionOverlays()
{
    if ((m_statsTable == nullptr) || (m_overlayPanel == nullptr) ||
        (m_view == nullptr)) {
        return;
    }
    m_overlayPanel->adjustSize();
    m_statsTable->move(14, 10);
    m_overlayPanel->move(
        qMax(0, m_view->width() - m_overlayPanel->width() - 14), 10);
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if ((watched == m_view) && (event->type() == QEvent::Resize)) {
        positionOverlays();
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::addMessage(const QString &message)
{
    m_messages.append(QStringLiteral("[%1] %2")
                          .arg(QDateTime::currentDateTime().toString(
                              QStringLiteral("hh:mm:ss")))
                          .arg(message));
    while (m_messages.size() > 8) {
        m_messages.removeFirst();
    }
    m_messageLabel->setText(m_messages.join(QStringLiteral("<br>")));
}

QString MainWindow::formatValue(double value) const
{
    if (m_service->sampleMode() == WaveformCodec::ModeInt16Mv) {
        /* 样本单位mV，界面统一显示V，保留4位小数。 */
        return QString::number(value / 1000.0, 'f', 4) + QStringLiteral(" V");
    }
    return QString::number(qint64(value));
}

int MainWindow::pickCursor(double xMs) const
{
    if (m_hasCursor1 && qAbs(xMs - m_cursor1X) <= kCursorGrabMs) {
        return 1;
    }
    if (m_hasCursor2 && qAbs(xMs - m_cursor2X) <= kCursorGrabMs) {
        return 2;
    }
    if (!m_hasCursor1) {
        return 1;
    }
    if (!m_hasCursor2) {
        return 2;
    }
    /* 两游标都已存在：吸附到较近者。 */
    const double d1 = qAbs(xMs - m_cursor1X);
    const double d2 = qAbs(xMs - m_cursor2X);
    return (d1 <= d2) ? 1 : 2;
}

void MainWindow::setFollowMode(bool follow)
{
    if (m_followMode == follow) {
        return;
    }
    m_followMode = follow;
    if (follow) {
        m_followLabel->setText(QStringLiteral("跟随中"));
        m_followLabel->setStyleSheet(
            QStringLiteral("color:#2E9E5B;font-weight:600;"));
        addMessage(QStringLiteral("已恢复自动跟随实时波形"));
    } else {
        m_followLabel->setText(QStringLiteral("手动浏览(双击恢复跟随)"));
        m_followLabel->setStyleSheet(
            QStringLiteral("color:#C7502B;font-weight:600;"));
    }
}

void MainWindow::onChartClicked(const QPointF &widgetPos)
{
    const QPointF value = m_chart->mapToValue(widgetPos, m_cursor1);
    const int cursor = pickCursor(value.x());
    if (cursor == 1) {
        m_hasCursor1 = true;
        m_cursor1X = value.x();
    } else {
        m_hasCursor2 = true;
        m_cursor2X = value.x();
    }
    onRefresh();
}

void MainWindow::onRubberZoom(const QPointF &startPos, const QPointF &endPos)
{
    const double v1 = m_chart->mapToValue(startPos, m_cursor1).x();
    const double v2 = m_chart->mapToValue(endPos, m_cursor1).x();
    double low = qMin(v1, v2);
    double high = qMax(v1, v2);
    if (high - low < kMinSpanMs) {
        return; /* 过窄选区忽略，避免误触放大。 */
    }
    if (high - low > kMaxSpanMs) {
        high = low + kMaxSpanMs;
    }
    m_axisX->setRange(QDateTime::fromMSecsSinceEpoch(qint64(low)),
                      QDateTime::fromMSecsSinceEpoch(qint64(high)));
    setFollowMode(false);
}

void MainWindow::onWheelZoom(const QPointF &widgetPos, int steps)
{
    const QPointF v = m_chart->mapToValue(widgetPos, m_cursor1);
    const double f = (steps > 0) ? (1.0 / kWheelFactor) : kWheelFactor;

    const double x1 = double(m_axisX->min().toMSecsSinceEpoch());
    const double x2 = double(m_axisX->max().toMSecsSinceEpoch());
    const double nx1 = v.x() - (v.x() - x1) * f;
    const double nx2 = v.x() + (x2 - v.x()) * f;
    if ((nx2 - nx1) >= kMinSpanMs && (nx2 - nx1) <= kMaxSpanMs) {
        m_axisX->setRange(QDateTime::fromMSecsSinceEpoch(qint64(nx1)),
                          QDateTime::fromMSecsSinceEpoch(qint64(nx2)));
    }

    const double y1 = m_axisY->min();
    const double y2 = m_axisY->max();
    const double ny1 = v.y() - (v.y() - y1) * f;
    const double ny2 = v.y() + (y2 - v.y()) * f;
    if (ny2 > ny1) {
        m_axisY->setRange(ny1, ny2);
    }
    setFollowMode(false);
}

void MainWindow::onPanDelta(const QPointF &deltaPx)
{
    const QRectF area = m_chart->plotArea();
    if ((area.width() <= 1.0) || (area.height() <= 1.0)) {
        return;
    }
    const qint64 x1 = m_axisX->min().toMSecsSinceEpoch();
    const qint64 x2 = m_axisX->max().toMSecsSinceEpoch();
    const double xSpan = double(x2 - x1);
    const double dxMs = -deltaPx.x() * xSpan / area.width();
    m_axisX->setRange(
        QDateTime::fromMSecsSinceEpoch(x1 + qint64(dxMs)),
        QDateTime::fromMSecsSinceEpoch(x2 + qint64(dxMs)));

    const double y1 = m_axisY->min();
    const double y2 = m_axisY->max();
    const double dy = deltaPx.y() * (y2 - y1) / area.height();
    m_axisY->setRange(y1 + dy, y2 + dy);

    setFollowMode(false);
}

void MainWindow::onDoubleClicked()
{
    setFollowMode(true);
}

void MainWindow::updateCursorSeries(double yMin, double yMax)
{
    if (m_hasCursor1) {
        m_cursor1->replace({QPointF(m_cursor1X, yMin), QPointF(m_cursor1X, yMax)});
    } else {
        m_cursor1->clear();
    }
    if (m_hasCursor2) {
        m_cursor2->replace({QPointF(m_cursor2X, yMin), QPointF(m_cursor2X, yMax)});
    } else {
        m_cursor2->clear();
    }
}

void MainWindow::onRefresh()
{
    if (m_paused) {
        return;
    }

    /* 跟随模式：把时间窗锁定到最新数据；手动模式保持用户设定不变。 */
    if (m_followMode) {
        double latest = 0.0;
        for (int ch = 0; ch < 16; ++ch) {
            if (m_service->channelHasData(ch)) {
                latest = qMax(latest, m_service->latestTime(ch));
            }
        }
        if (latest <= 0.0) {
            const QDateTime now = QDateTime::currentDateTime();
            m_axisX->setRange(now.addMSecs(-qint64(kWindowMs)), now);
        } else {
            m_axisX->setRange(
                QDateTime::fromMSecsSinceEpoch(qint64(latest - kWindowMs)),
                QDateTime::fromMSecsSinceEpoch(qint64(latest)));
        }
    }
    const double tStart = double(m_axisX->min().toMSecsSinceEpoch());
    const double tEnd = double(m_axisX->max().toMSecsSinceEpoch());

    /* 自适应时间标签：窄窗显示毫秒，宽窗只显示到秒/日期（参考WSRTT）。 */
    const double spanMs = tEnd - tStart;
    m_axisX->setFormat(spanMs < 10000.0
                           ? QStringLiteral("hh:mm:ss.zzz")
                           : (spanMs < 86400000.0
                                  ? QStringLiteral("hh:mm:ss")
                                  : QStringLiteral("MM-dd hh:mm")));

    double yMin = 0.0;
    double yMax = 0.0;
    bool yValid = false;
    QVector<QVector<QPointF>> channelWindows;
    channelWindows.resize(16);

    for (int ch = 0; ch < 16; ++ch) {
        const bool wanted = m_channelBoxes[ch]->isChecked();
        if (!wanted) {
            m_series[ch]->clear();
            continue;
        }
        channelWindows[ch] = m_service->windowData(ch, tStart, tEnd);
        if (channelWindows[ch].isEmpty()) {
            m_series[ch]->clear();
            continue;
        }
        for (const QPointF &point : channelWindows[ch]) {
            if (!yValid) {
                yMin = point.y();
                yMax = point.y();
                yValid = true;
            } else {
                yMin = qMin(yMin, point.y());
                yMax = qMax(yMax, point.y());
            }
        }
    }

    /* Y轴自动量程仅在跟随模式生效；留8%边距避免曲线贴边。 */
    if (m_followMode && yValid) {
        const double span = qMax<qreal>(yMax - yMin, 1.0);
        m_axisY->setRange(yMin - span * 0.08, yMax + span * 0.08);
    }
    m_axisY->setTitleText(
        (m_service->sampleMode() == WaveformCodec::ModeInt16Mv)
            ? QStringLiteral("电压 (V)")
            : QStringLiteral("原始码"));

    for (int ch = 0; ch < 16; ++ch) {
        const QVector<QPointF> &window = channelWindows[ch];
        if (window.isEmpty()) {
            continue;
        }
        QVector<QPointF> decimated;
        if (window.size() <= kMaxDisplayPoints) {
            decimated = window;
        } else {
            /* 分桶取min/max对，保留视觉包络。 */
            const int bucket =
                (window.size() + kMaxDisplayPoints - 1) / kMaxDisplayPoints;
            decimated.reserve(window.size() / bucket * 2 + 2);
            for (int start = 0; start < window.size(); start += bucket) {
                const int end = qMin(start + bucket, window.size());
                double minV = window.at(start).y();
                double maxV = window.at(start).y();
                for (int i = start + 1; i < end; ++i) {
                    minV = qMin<qreal>(minV, window.at(i).y());
                    maxV = qMax<qreal>(maxV, window.at(i).y());
                }
                decimated.append(QPointF(window.at(start).x(), minV));
                decimated.append(QPointF(window.at(end - 1).x(), maxV));
            }
        }
        m_series[ch]->replace(decimated);
    }

    updateCursorSeries(m_axisY->min(), m_axisY->max());

    /* 统计表：仅列出勾选且有数据的通道。 */
    QVector<int> statChannels;
    for (int ch = 0; ch < 16; ++ch) {
        if (m_channelBoxes[ch]->isChecked() && m_service->channelHasData(ch)) {
            statChannels.append(ch);
        }
    }
    m_statsTable->setRowCount(statChannels.size());
    for (int row = 0; row < statChannels.size(); ++row) {
        const int ch = statChannels.at(row);
        const WaveformStats stats = m_service->windowStats(ch, tStart, tEnd);
        QTableWidgetItem *nameItem = new QTableWidgetItem(
            QStringLiteral("CH%1").arg(ch + 1));
        nameItem->setForeground(kChannelColors[ch]);
        m_statsTable->setItem(row, 0, nameItem);

        QString p1Text = QStringLiteral("-");
        QString p2Text = QStringLiteral("-");
        QString diffText = QStringLiteral("-");
        if (m_hasCursor1) {
            bool ok1 = false;
            const double v1 = m_service->valueAt(ch, m_cursor1X, &ok1);
            if (ok1) {
                p1Text = formatValue(v1);
            }
        }
        if (m_hasCursor2) {
            bool ok2 = false;
            const double v2 = m_service->valueAt(ch, m_cursor2X, &ok2);
            if (ok2) {
                p2Text = formatValue(v2);
            }
        }
        if (m_hasCursor1 && m_hasCursor2) {
            bool okA = false;
            bool okB = false;
            const double v1 = m_service->valueAt(ch, m_cursor1X, &okA);
            const double v2 = m_service->valueAt(ch, m_cursor2X, &okB);
            if (okA && okB) {
                diffText = formatValue(v1 - v2);
            }
        }
        m_statsTable->setItem(row, 1, new QTableWidgetItem(p1Text));
        m_statsTable->setItem(row, 2, new QTableWidgetItem(p2Text));
        m_statsTable->setItem(row, 3, new QTableWidgetItem(diffText));
        m_statsTable->setItem(
            row, 4, new QTableWidgetItem(stats.valid
                                             ? formatValue(stats.maxValue)
                                             : QStringLiteral("-")));
        m_statsTable->setItem(
            row, 5, new QTableWidgetItem(stats.valid
                                             ? formatValue(stats.minValue)
                                             : QStringLiteral("-")));
        m_statsTable->setItem(
            row, 6, new QTableWidgetItem(stats.valid
                                             ? formatValue(stats.avgValue)
                                             : QStringLiteral("-")));
    }
}

void MainWindow::onConnectionChanged(bool connected, const QString &description)
{
    if (connected) {
        m_linkPill->setText(QStringLiteral("已连接 %1").arg(description));
        m_linkPill->setObjectName(QStringLiteral("linkPillOn"));
        m_statusLink->setText(
            QStringLiteral("监听 0.0.0.0:6000 · 客户端 %1").arg(description));
    } else {
        m_linkPill->setText(QStringLiteral("未连接"));
        m_linkPill->setObjectName(QStringLiteral("linkPillOff"));
        m_statusLink->setText(
            QStringLiteral("监听 0.0.0.0:6000 · 未连接"));
    }
    /* objectName变化后需重新应用样式。 */
    m_linkPill->style()->unpolish(m_linkPill);
    m_linkPill->style()->polish(m_linkPill);
}

void MainWindow::onDeviceStatus(int state, quint32 revision, quint16 sendDrops)
{
    QString stateText;
    switch (state) {
    case 1:
        stateText = QStringLiteral("上传中");
        break;
    case 2:
        stateText = QStringLiteral("试验忙·暂停");
        break;
    default:
        stateText = QStringLiteral("空闲");
        break;
    }
    m_stateLabel->setText(QStringLiteral("设备：%1").arg(stateText));
    m_statusRight->setText(
        QStringLiteral("表版本:%1 发送丢包:%2 接收丢包:%3 收包:%4")
            .arg(revision)
            .arg(sendDrops)
            .arg(m_service->rxDrops())
            .arg(m_service->rxPackets()));
}

void MainWindow::onChannelToggled()
{
    /* 以信号发送者定位通道，避免一次批量勾选触发16条0x08帧。 */
    auto *box = qobject_cast<QCheckBox *>(sender());
    if (box == nullptr) {
        return;
    }
    int channel = -1;
    for (int i = 0; i < 16; ++i) {
        if (m_channelBoxes[i] == box) {
            channel = i;
            break;
        }
    }
    if (channel >= 0) {
        m_service->setChannelEnabled(channel, box->isChecked());
    }
}

void MainWindow::onModeOrRateChanged()
{
    const WaveformCodec::SampleMode mode =
        m_modeBox->currentIndex() == 1 ? WaveformCodec::ModeInt24Raw
                                       : WaveformCodec::ModeInt16Mv;
    /* 单位切换时清缓存，避免新旧量纲混在同一缓冲。 */
    if (mode != m_service->sampleMode()) {
        m_hasCursor1 = false;
        m_hasCursor2 = false;
        m_service->clearBuffers();
    }
    const int rate = m_rateBox->currentText().left(4).simplified().toInt();
    m_service->applyConfig(mode, rate > 0 ? rate : 1000);
}

void MainWindow::onPauseToggled(bool paused)
{
    m_paused = paused;
    m_pauseButton->setText(paused ? QStringLiteral("继续") : QStringLiteral("暂停"));
    addMessage(paused ? QStringLiteral("显示已暂停（后台继续接收缓存）")
                      : QStringLiteral("显示已恢复"));
}

void MainWindow::onSaveClicked()
{
    const QString defaultName =
        QStringLiteral("waveform_%1.csv")
            .arg(QDateTime::currentDateTime().toString(
                QStringLiteral("yyyyMMdd_hhmmss")));
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("保存波形CSV"), defaultName,
        QStringLiteral("CSV文件 (*.csv)"));
    if (path.isEmpty()) {
        return;
    }
    if (m_service->exportCsv(path)) {
        addMessage(QStringLiteral("已保存：%1").arg(path));
    } else {
        addMessage(QStringLiteral("保存失败：%1").arg(path));
    }
}

void MainWindow::onClearClicked()
{
    m_service->clearBuffers();
    m_hasCursor1 = false;
    m_hasCursor2 = false;
    for (auto *series : m_series) {
        series->clear();
    }
    addMessage(QStringLiteral("缓存与游标已清空"));
}
