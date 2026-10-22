/** @file MainWindow.h @brief 通道波形工具主窗口：16通道勾选、单图滚动波形、WSRTT式缩放与双游标测量 */
#pragma once

#include <QChartView>
#include <QChart>
#include <QDateTimeAxis>
#include <QEvent>
#include <QLineSeries>
#include <QMainWindow>
#include <QValueAxis>

#include "../service/WaveformService.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QTableWidget;
class QTimer;

/**
 * @class ChartView
 * @brief WSRTT风格交互的QChartView：
 *        单击=落游标（信号chartClicked）；左键拖框=横向放大（rubberBandZoom）；
 *        滚轮=以光标为中心缩放XY（wheelZoom）；中键拖动=平移（panDelta）；
 *        双击=恢复自动跟随（doubleClicked）。
 */
class ChartView : public QChartView
{
    Q_OBJECT

public:
    explicit ChartView(QWidget *parent = nullptr);
    explicit ChartView(QChart *chart, QWidget *parent = nullptr);

signals:
    /** @brief 左键按下后位移<5px的释放（部件坐标），主窗口换算数值落游标。 */
    void chartClicked(const QPointF &widgetPos);

    /** @brief 左键拖框完成（部件坐标），主窗口按两点x值横向放大。 */
    void rubberBandZoom(const QPointF &startPos, const QPointF &endPos);

    /** @brief 滚轮（部件坐标+方向），以光标为中心缩放。 */
    void wheelZoom(const QPointF &widgetPos, int delta);

    /** @brief 中键拖动增量（部件坐标px），平移视图。 */
    void panDelta(const QPointF &deltaPx);

    /** @brief 双击空白处，恢复自动量程跟随。 */
    void doubleClicked();

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    class QRubberBand *m_rubber = nullptr; /**< 拖框选区橡皮筋。 */
    QPointF m_pressPos;                    /**< 左键按下位置。 */
    QPointF m_lastMidPos;                  /**< 中键上一位置。 */
    bool m_leftPressed = false;
    bool m_midPressed = false;
};

/**
 * @class MainWindow
 * @brief 工具唯一界面：顶部状态栏 + 通道勾选行 + 单一滚动波形图。
 *
 *        波形图横轴为墙钟时间（epoch毫秒，自适应标签：窗口<10秒显示毫秒）；
 *        左上角统计表（通道/点1/点2/差/最大/最小/平均，双游标测量）；
 *        右上角提示信息区。缩放交互参考WSRTT客户端：滚轮缩放、拖框横向放大、
 *        中键平移、双击恢复自动跟随；手动浏览期间数据继续缓存，恢复即回到实时。
 */
class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);

private slots:
    void onRefresh();
    void onConnectionChanged(bool connected, const QString &description);
    void onDeviceStatus(int state, quint32 revision, quint16 sendDrops);
    void onChannelToggled();
    void onModeOrRateChanged();
    void onPauseToggled(bool paused);
    void onSaveClicked();
    void onClearClicked();

    /* 波形图交互（ChartView信号）。 */
    void onChartClicked(const QPointF &widgetPos);
    void onRubberZoom(const QPointF &startPos, const QPointF &endPos);
    void onWheelZoom(const QPointF &widgetPos, int delta);
    void onPanDelta(const QPointF &deltaPx);
    void onDoubleClicked();

private:
    void buildUi();
    void addMessage(const QString &message);
    QString formatValue(double value) const;
    void updateTopStatus();
    void updateCursorSeries(double yMin, double yMax);
    int pickCursor(double xMs) const;
    void setFollowMode(bool follow);
    void positionOverlays();
    bool eventFilter(QObject *watched, QEvent *event) override;

    /** 默认实时窗口宽度与游标吸附距离（毫秒）；单通道绘制点数上限。 */
    static constexpr double kWindowMs = 4000.0;
    static constexpr double kCursorGrabMs = 400.0;
    static constexpr int kMaxDisplayPoints = 1200;

    ToolServer *m_server = nullptr;        /**< TCP链路服务。 */
    WaveformService *m_service = nullptr;  /**< 波形数据服务。 */

    /* 顶部状态区：唯一连接/运行状态指示（状态点+文案）。 */
    QLabel *m_statusDot = nullptr;       /**< 状态圆点（灰未连/绿上传/黄试验忙）。 */
    QLabel *m_topStatusLabel = nullptr;  /**< 简明状态文案。 */
    bool m_connected = false;
    int m_deviceState = -1;              /**< 最近0x0A状态；-1未知。 */

    /* 通道与控制行。 */
    QWidget *m_channelRow = nullptr;
    QCheckBox *m_channelBoxes[16];

    /* 波形图。 */
    QChart *m_chart = nullptr;
    QDateTimeAxis *m_axisX = nullptr;  /**< 墙钟时间轴（epoch毫秒）。 */
    QValueAxis *m_axisY = nullptr;
    QLineSeries *m_series[16];
    QLineSeries *m_cursor1 = nullptr;
    QLineSeries *m_cursor2 = nullptr;
    ChartView *m_view = nullptr;
    QTableWidget *m_statsTable = nullptr;

    /* 提示信息区。 */
    QCheckBox *m_messageCheck = nullptr;
    QCheckBox *m_channelRowCheck = nullptr;
    QLabel *m_messageLabel = nullptr;
    QWidget *m_overlayPanel = nullptr;

    /* 控制项。 */
    QComboBox *m_rateBox = nullptr;
    QComboBox *m_modeBox = nullptr;
    QPushButton *m_pauseButton = nullptr;

    /* 底部状态栏。 */
    QLabel *m_statusLink = nullptr;
    QLabel *m_statusRight = nullptr;
    QLabel *m_followLabel = nullptr;   /**< 跟随/手动浏览指示。 */

    QTimer *m_refreshTimer = nullptr;
    QStringList m_messages;      /**< 最近事件（提示信息区滚动显示）。 */
    bool m_paused = false;       /**< 暂停刷新（后台继续缓存）。 */
    bool m_followMode = true;    /**< true=自动跟随最新窗口；false=用户手动浏览。 */
    bool m_hasCursor1 = false;
    bool m_hasCursor2 = false;
    double m_cursor1X = 0.0;     /**< epoch毫秒。 */
    double m_cursor2X = 0.0;
};
