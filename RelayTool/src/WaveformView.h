#pragma once
#include <QQuickPaintedItem>
#include <QDateTime>
#include <QPointF>
#include <QRectF>
#include <QPixmap>
#include <QUrl>
#include <QElapsedTimer>
#include <QFutureSynchronizer>
#include <vector>
#include <QVector>
#include "ChannelCalibration.h"
#include "engine/CsvExporter.h"
#include "engine/RingBuffer.h"
#include "engine/StatisticsEngine.h"
#include "engine/TrendStore.h"
#include "AlarmEngine.h"

/** @brief 示波器风格多通道波形图（QQuickPaintedItem + QPainter自绘，不依赖Qt Charts）。
 *
 * 多路信号：setChannelEnabled 使能至多8路（各自颜色、同屏叠加）；图例点击切换主通道
 * （决定游标取值/统计/趋势通道）。切换只影响显示，新使能通道从当前时刻开始积累。
 *
 * 电压/电流：指定一路电流基准（setRefs 同时给电压基准）后启用双Y轴——V路挂左轴、
 * 电流路按 变比×原始+偏置 换算为安培挂右轴；统计框自动给出
 * P=mean(v·i)（同步采样逐点乘）、S=Vrms×Irms、PF=P/S；趋势记录 Vrms/Irms/P。
 *
 * 测量统计：统计窗口 statsWindow（0.2/1/5s 固定滑动窗=增量计算，0=可见窗口），
 * 游标开启时优先游标区间；输出主通道 Vpp/Max/Min/Mean/RMS/N。
 *
 * 性能：每路独立滚动缓冲（总点数自适应上限≈250万点防内存膨胀），绘制每路抽稀≤3000段，
 * 统计为单调双端队列+累计和增量算法（绘制零重算，悬停不触发）。
 *
 * 交互：滚轮X缩放（Ctrl+滚轮双侧Y缩放）、左键拖拽平移（图例/游标命中优先）、
 * 双击/右键=复位、悬停十字读数（双轴时同屏给出V与A读数）。exportCsv 导出
 * 当前屏幕可见范围内全部使能通道（电流路按安培、表头带 _V/_A 单位后缀）。 */
class WaveformView : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(bool replayValues MEMBER replayValues_)
    Q_PROPERTY(int primaryChannel READ mainChannel NOTIFY mainChannelChanged)
    Q_PROPERTY(double range READ range WRITE setRange NOTIFY rangeChanged)                     ///< AI硬件量程（±range V，左轴自动模式）
    Q_PROPERTY(double windowSeconds READ windowSeconds WRITE setWindowSeconds NOTIFY windowSecondsChanged) ///< 自动跟随的X窗口（秒）
    Q_PROPERTY(qint64 startEpochMs READ startEpochMs WRITE setStartEpochMs NOTIFY startEpochMsChanged) ///< 采集起点墙钟毫秒（0=相对秒刻度）
    Q_PROPERTY(bool frozen READ frozen WRITE setFrozen NOTIFY frozenChanged)                   ///< 冻结显示（Run/Stop）
    Q_PROPERTY(bool cursorsVisible READ cursorsVisible WRITE setCursorsVisible NOTIFY cursorsVisibleChanged) ///< 游标测量开关
    Q_PROPERTY(double statsWindow READ statsWindow WRITE setStatsWindow NOTIFY statsWindowChanged) ///< 统计窗口秒数：0.2/1/5；0=按可见窗口
    Q_PROPERTY(bool trendMode READ trendMode WRITE setTrendMode NOTIFY trendModeChanged)       ///< 趋势视图开关
    Q_PROPERTY(int spectrumWindow READ spectrumWindow WRITE setSpectrumWindow NOTIFY spectrumWindowChanged)
    Q_PROPERTY(bool spectrumMode READ spectrumMode WRITE setSpectrumMode NOTIFY spectrumModeChanged) ///< FFT频谱视图（已选通道叠加，Hanning窗+THD）
    Q_PROPERTY(bool triggerArmed READ triggerArmed NOTIFY triggerArmedChanged)          ///< 触发已武装（等一次过阈即定位视图）
    Q_PROPERTY(bool triggerAuto READ triggerAuto WRITE setTriggerAuto NOTIFY triggerAutoChanged) ///< Auto模式：命中后自动重新武装（示波器Normal习惯）
public: // 注意：Q_INVOKABLE 必须在 public 区，moc 不注册私有区方法（此前 armTrigger 等曾在 private 区导致 QML 调不到）
    Q_INVOKABLE void armTrigger(int edge, double level, int preTriggerPercent);          ///< 武装软件触发：edge 0=上升沿 1=下降沿
    Q_INVOKABLE void disarmTrigger() { triggerArmed_ = false; emit triggerArmedChanged(); update(); }
    bool triggerAuto() const { return trigAuto_; }
    void setTriggerAuto(bool on) { if (trigAuto_ != on) { trigAuto_ = on; emit triggerAutoChanged(); } }
    Q_INVOKABLE bool exportPng(const QUrl& fileUrl);   ///< 波形区渲染为PNG（直接复用paint到QImage，避开grabToImage对PaintedItem的限制）
    bool triggerArmed() const { return triggerArmed_; }
    Q_PROPERTY(QVariantList alarmEvents READ alarmEvents NOTIFY alarmEventsChanged)   ///< 报警历史事件（新在前）
    Q_PROPERTY(QVariantList alarmActive READ alarmActive NOTIFY alarmActiveChanged)   ///< 当前激活报警
    Q_PROPERTY(int alarmActiveCount READ alarmActiveCount NOTIFY alarmActiveChanged)  ///< 激活报警数（图例红闪/徽标）
    Q_PROPERTY(int timeBase READ timeBase WRITE setTimeBase NOTIFY timeBaseChanged)           ///< X轴基准：0=绝对墙钟（默认）1=相对时间T+ 2=样本点数Index（与CSV同口径）
public:
    enum TimeBase { TimeAbsolute = 0, TimeRelative = 1, TimeSamples = 2 };

    explicit WaveformView(QQuickItem* parent = nullptr);
    ~WaveformView() override;

    void paint(QPainter* painter) override;

    double range() const { return range_; }
    double windowSeconds() const { return windowSeconds_; }
    qint64 startEpochMs() const { return startEpochMs_; }
    bool frozen() const { return frozen_; }
    bool cursorsVisible() const { return cursorsVisible_; }
    double statsWindow() const { return statsWindow_; }
    bool trendMode() const { return trendMode_; }
    int spectrumWindow() const { return spectrumWindow_; }
    void setSpectrumWindow(int window);
    bool spectrumMode() const { return spectrumMode_; }
    QVariantList alarmEvents() const { return alarm_.events(); }
    QVariantList alarmActive() const { return alarm_.activeList(); }
    int alarmActiveCount() const { return alarm_.activeCount(); }
    Q_INVOKABLE void setAlarmConfig(int channel, bool enable, double low, double high, double deadband, int delayBlocks);
    Q_INVOKABLE QVariantList alarmConfig(int channel) const;   ///< [enable, low, high, deadband, delayBlocks]
    Q_INVOKABLE void clearAlarmEvents() { alarm_.clearEvents(); }
    int timeBase() const { return timeBase_; }

    // ===== 多路信号 API（QML调用） =====
    Q_INVOKABLE bool setChannelEnabled(int channel, bool on);  ///< 使能/禁用显示通道（最多8路；成功返回true）
    Q_INVOKABLE bool channelEnabled(int channel) const;        ///< 查询通道是否使能
    Q_INVOKABLE void setMainChannel(int channel);              ///< 主通道（游标取值/统计/趋势对象）
    Q_INVOKABLE int mainChannel() const { return mainChannel_; }
    Q_INVOKABLE void setRefs(int voltageChannel, int currentChannel);       ///< 电压/电流基准通道（-1=未指定；指定后启用功率测量与右轴）
    Q_INVOKABLE QString channelLegend() const;                 ///< 图例文本（供QML提示当前配色）
    Q_INVOKABLE static QString channelName(int channel);       ///< 通道显示名（转发校准模型：电压N(AIxx)/电流N(AIxx)）
    Q_INVOKABLE double lastRaw(int channel) const { return channel >= 0 && channel < 32 ? lastRaw_[channel] : 0; } ///< 该通道最新原始值（校准页辅助读数）

    // ===== 纯函数（公有：供单元测试与异步导出复用，不触任何成员状态） =====
    /** @brief 原地 radix-2 FFT（n须为2的幂）。 */
    static void fftRadix2(double* re, double* im, int n);

    // ===== 频谱结果（drawSpectrum 绘制与单元测试共用；200ms节流调用 computeSpectrum 填充） =====
    Q_INVOKABLE void refreshTranslations();
    void computeSpectrum();                                            ///< 按当前统计窗口重算频谱（游标区间/固定窗/可见窗口，超长截取最新131072点）
    double spectrumF0() const { return specF0_; }                      ///< 基波频率（Hz）
    double spectrumVrms() const { return specVrms_; }                  ///< 基波有效值（V）
    double spectrumThd() const { return specThd_; }                    ///< 总谐波失真（%，IEC简化口径）
    int spectrumN() const { return specNIn_; }                         ///< 本次分析的统计窗口点数
    int spectrumNfft() const { return specNfft_; }                     ///< FFT长度（窗口点数补零到2的幂）
    int spectrumMaxHarmonic() const { return specMaxH_; }              ///< THD口径内最高次谐波

    // ===== 通道线性校准 y = k·x + b（转发 cal_；显示与统计统一生效；存 EXE目录 calibration.ini） =====
    Q_INVOKABLE void setCalibration(int channel, double k, double b); ///< 单通道设置（实时生效于后续数据）
    Q_INVOKABLE double calibrationK(int channel) const { return cal_.k(channel); }
    Q_INVOKABLE double calibrationB(int channel) const { return cal_.b(channel); }
    Q_INVOKABLE void resetCalibration(int channel = -1);       ///< -1=全部复位为 k=1,b=0
    Q_INVOKABLE bool saveCalibration() const { return cal_.save(); }  ///< 写 calibration.ini（构造时自动加载）

    Q_INVOKABLE bool exportCsv(const QUrl& fileUrl);
    /** @brief 后台线程导出（大文件不卡界面）；结果经 exportFinished 回报。数据经COW快照，与采集并发安全。 */
    Q_INVOKABLE void exportCsvAsync(const QUrl& fileUrl);
    Q_INVOKABLE void resetView();     ///< 复位：恢复自动跟随、双侧Y自适应并解除冻结
    Q_INVOKABLE void zoomIn();        ///< 时间轴放大（视图中心或光标处）
    Q_INVOKABLE void zoomOut();       ///< 时间轴缩小
    Q_INVOKABLE void autoScaleY();    ///< 双侧Y自适应：按各自可见数据min/max+10%余量

public slots:
    void setRange(double range);
    void setWindowSeconds(double seconds);
    void setStartEpochMs(qint64 epochMs);
    void setFrozen(bool frozen);
    void setCursorsVisible(bool visible);
    void setStatsWindow(double seconds);
    void setTrendMode(bool mode);
    void setSpectrumMode(bool mode);
    void setTimeBase(int mode);
    void clear();
    /** @brief 追加一个交错数据块；冻结或拖拽期间只入缓冲不重绘。 */
    void appendBlock(quint64 firstIndex, double rate, const QVector<double>& interleaved);

signals:
    void mainChannelChanged();
    void rangeChanged();
    void windowSecondsChanged();
    void startEpochMsChanged();
    void frozenChanged();
    void cursorsVisibleChanged();
    void statsWindowChanged();
    void trendModeChanged();
    void spectrumWindowChanged();
    void spectrumModeChanged();
    void alarmEventsChanged();
    void alarmActiveChanged();
    void triggerArmedChanged();
    void triggerFired(const QString& summary);   ///< 触发命中（时间/电平摘要），QML 提示用
    void triggerAutoChanged();
    void timeBaseChanged();
    void calibrationChanged();   ///< 校准表变化（设置/复位后；页面据此回填输入框）
    void exportFinished(bool ok, const QString& path); ///< 异步导出完成回报

protected:
    void wheelEvent(QWheelEvent* event) override;
    void mouseUngrabEvent() override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void hoverMoveEvent(QHoverEvent* event) override;
    void hoverLeaveEvent(QHoverEvent* event) override;

private:
    friend class TestWaveInteraction;
    static constexpr int kMaxChannels = 8;          ///< 同屏最多路数（性能与可读性）
    static constexpr double kTotalPointsBudget = 2.5e6; ///< 多路滚动缓冲总点数预算（防内存膨胀）

    QRectF plotRect() const;
    bool anyCurrentAxis() const;                    ///< 是否存在电流基准（决定右轴与右侧留白）
    void timeRange(double& t0, double& t1) const;
    void valueRangeV(double& y0, double& y1) const; ///< 左轴（V）
    mutable bool currentBoundsDirty_ = true;
    mutable double currentBoundsLow_ = qQNaN(), currentBoundsHigh_ = qQNaN();
    double currentDisplayFactor() const;
    QString currentDisplayUnit() const;
    void valueRangeA(double& y0, double& y1) const; ///< 右轴（A）
    double timeAt(double x) const;
    double valueAtV(double y) const;
    double valueAtA(double y) const;
    void zoomTime(double anchorTime, double factor);
    void zoomValueBoth(double anchorV, double anchorA, double factor); ///< 双侧Y同步缩放
    QString timeLabel(double seconds) const;
    /** @brief X轴刻度标签：1-2-5步长吸附后的整齐时刻（digits=小数位，随步长自适应；相对模式给 T+xx.xs）。 */
    QString tickLabel(double relSec, double step, int digits) const;
    /** @brief 悬停/游标时刻读数：跟随 timeBase（绝对=hh:mm:ss.zzz，相对=T+xx.xxxs），保持毫秒精度。 */
    QString axisTimeText(double relSec) const;
    QColor channelColor(int channel) const;
    int cursorNear(double x) const;
    double cursorX(int index) const;
    double retentionSeconds() const;                ///< 滚动缓冲保留时长（按路数与采样率自适应）
    void resetStatsEngine(bool reseed);
    void recomputeStats();
    void resetTrend();
    void drawLegend(QPainter* painter, const QRectF& plot);
    QString staticLayerKey(double t0, double t1, const QRectF& area) const; ///< 静态层失效判据（视图参数指纹）
    void renderStaticLayer(QPainter* source, double t0, double t1, const QRectF& area); ///< 网格/坐标轴/图例缓存
    void drawAxes(QPainter* painter, const QRectF& plot, double t0, double t1);
    void drawCursors(QPainter* painter, const QRectF& plot, double t0, double t1);
    void drawMeasurements(QPainter* painter, const QRectF& plot);
    void drawTrend(QPainter* painter, const QRectF& plot, double t0, double t1);
    void computeSpectrum(int channel);
    void drawSpectrum(QPainter* painter, const QRectF& plot);          ///< FFT频谱：主通道当前统计窗口，Hanning窗+谐波柱+THD

    bool replayValues_ = false;
    double calibratedValue(int ch, double raw) const { return replayValues_ ? raw : raw * cal_.k(ch) + cal_.b(ch); }
    double range_ = 10;
    double windowSeconds_ = 30;
    qint64 startEpochMs_ = 0;
    double lastRate_ = 0;
    bool hidden_[32] = {};             ///< 图例临时隐藏曲线，不改变采集选择或历史数据
    bool enabled_[32];                  ///< 各通道显示使能
    const RingBuffer<QPointF>& displaySeries(int ch) const { return frozen_ ? frozenSeries_[ch] : series_[ch]; }
    RingBuffer<QPointF> frozenSeries_[32];
    TrendStore frozenTrend_;
    RingBuffer<QPointF> series_[32];   ///< 各通道滚动缓冲（engine/RingBuffer，显示单位：V或换算后A）
    int activeCount_ = 0;
    int mainChannel_ = 0;               ///< 主通道（统计/游标/趋势对象）
    int vRef_ = -1, iRef_ = -1;         ///< 电压/电流基准通道（-1=未指定）
    ChannelCalibration cal_;            ///< 通道线性校准模型（构造时自动加载 calibration.ini）
    double lastRaw_[32];                ///< 各通道最新原始值（校准前的采样值，校准页辅助读数）
    bool follow_ = true;
    bool yAuto_ = true;
    double viewT0_ = 0, viewT1_ = 30;
    double yLoV_ = -10, yHiV_ = 10;    ///< 左轴手动范围（yAuto_=false时生效）
    double yLoA_ = -10, yHiA_ = 10;    ///< 右轴手动范围
    bool frozen_ = false;
    double freezeT0_ = 0, freezeT1_ = 30;
    bool cursorsVisible_ = false;
    double cursorA_ = 1.0 / 3, cursorB_ = 2.0 / 3;
    int draggingCursor_ = -1;
    bool dragging_ = false;
    double pressT0_ = 0, pressT1_ = 30;
    QPointF lastPos_;
    QPointF hoverPos_;
    bool hovering_ = false;
    QFutureSynchronizer<void> pendingExports_;
    QPixmap staticLayer_;               ///< 网格/轴/图例静态缓存层（悬停高频重绘时免重画）
    QString staticKey_;                 ///< 缓存层指纹
    QVector<QRectF> legendRects_;       ///< 上次绘制图例的命中区（点击切换曲线显示）
    QVector<int> legendChannels_;

    // 测量统计（主通道）与功率（基准通道）——增量引擎在 engine/StatisticsEngine
    double statsWindow_ = 1.0;
    StatisticsEngine statEngine_;
    bool statsDirty_ = true;
    double mMin_ = 0, mMax_ = 0, mMean_ = 0, mRms_ = 0, mVpp_ = 0;
    double mVrms_ = 0, mIrms_ = 0, mP_ = 0, mS_ = 0, mPF_ = 0;
    qint64 mN_ = 0;

    // 趋势序列（基准指定时=Vrms/Irms/P，否则=Mean/RMS/Vpp）——存储在 engine/TrendStore
    TrendStore trend_;
    bool trendMode_ = false;
    int spectrumWindow_ = 0; // 0: Hann/Hanning, 1: five-term flat top
    bool spectrumMode_ = false;
    // 频谱缓存（computeSpectrum填充、drawSpectrum绘制；200ms节流避免活动数据下每帧FFT）
    struct SpectrumTrace {
        int channel, n, nfft;
        double binHz, f0, rms, thd;
        std::vector<double> magnitude;
    };
    std::vector<SpectrumTrace> spectrumTraces_;
    QElapsedTimer specTimer_;
    std::vector<double> specMag_;      ///< 单边幅值谱（V峰值），下标k对应频率 k*rate/nFft
    QString specHarm_;                 ///< H2~H6幅值文本
    double specRate_ = 0, specBinHz_ = 0, specF0_ = 0, specThd_ = 0, specVrms_ = 0;
    int specNIn_ = 0, specNfft_ = 0, specK1_ = 0, specMaxH_ = 0;
    AlarmEngine alarm_;                 ///< 报警限值引擎（appendBlock喂值；配置存alarm.ini）
    bool triggerArmed_ = false;         ///< 软件触发武装状态
    int trigEdge_ = 0;                  ///< 0=上升沿 1=下降沿
    double trigLevel_ = 0;              ///< 触发电平（工程量）
    int trigPre_ = 25;                  ///< 预触发深度%（触发点位于视图左侧百分比）
    bool trigAuto_ = false;              ///< Auto：命中后自动重新武装
    int timeBase_ = TimeAbsolute;                 ///< X轴时间基准（枚举 TimeBase）
};
