#pragma once
#include "DataCollectConfig.h"
#include "NativeApi.h"
#include <QObject>
#include <QString>
#include <QTimer>
#include <QElapsedTimer>
#include <QVector>
#include <QVariantList>
#include <QUrl>
#include <atomic>
#include <memory>
#include <thread>
#include <vector>

class CsvRecorder;
class BinRecorder;

/** @brief 采集会话状态机（engine层，无UI偏好）：设备开配/读循环/模拟/回放/记录器。
 * 数据采集循环运行在独立std::thread（真实设备）或QTimer（模拟数据），
 * 通过信号把数据块、DI状态与统计发回GUI线程。
 *
 * 生命周期（无单独连接/断开步骤）：
 * - 开始采集 = 校验面板参数 → 打开并配置设备、启动AI/DI、进入读循环线程；
 *   勾选"模拟数据"时跳过硬件，由信号发生器定时产生正弦/方波数据块（无板卡也能演示/自检）；
 * - 停止采集 = 置取消标志，循环线程自行收尾AI/DI并回报samplingStopped，GUI槽里Close设备回到待机。
 * 采集循环内只发信号不改属性：跨线程属性统一由自连接的排队槽在GUI线程落地。 */
class AcquisitionEngine : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList replayChannels READ replayChannels NOTIFY replayMetadataChanged)
    Q_PROPERTY(bool replayCalibrated READ replayCalibrated NOTIFY replayMetadataChanged)
    Q_PROPERTY(int recordFormat READ recordFormat WRITE setRecordFormat NOTIFY recordFormatChanged) ///< 文件存储格式：0=CSV 1=BIN(float32) 2=双写
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)                       ///< idle/collecting/stopping
    Q_PROPERTY(QString configError READ configError NOTIFY configErrorChanged)     ///< 启动时config.ini读取/校验错误或保存失败
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusTextChanged)        ///< 状态说明文本
    Q_PROPERTY(double actualSampleRate READ actualSampleRate NOTIFY actualSampleRateChanged) ///< 驱动返回的实际采样率
    Q_PROPERTY(quint64 totalPoints READ totalPoints NOTIFY totalPointsChanged)     ///< 本次采集累计点数/通道
    Q_PROPERTY(quint64 bufferLeft READ bufferLeft NOTIFY bufferLeftChanged)        ///< 驱动缓冲剩余点数/通道
    Q_PROPERTY(double receiveSpeed READ receiveSpeed NOTIFY receiveSpeedChanged)   ///< 平均接收速度（点/秒/通道，主机耗时口径）
    Q_PROPERTY(QString csvFile READ csvFile NOTIFY csvFileChanged)                 ///< 当前正在写入的CSV文件
    Q_PROPERTY(int diMask READ diMask NOTIFY diMaskChanged)                        ///< 16路DI电平位图：位n=P(n/2).(n%2)
    Q_PROPERTY(qint64 startEpochMs READ startEpochMs NOTIFY samplingStarted)       ///< 本次采集起点的墙钟毫秒（波形X轴绝对时间用）
    // 启动时从config.ini读入的初始值（读取失败时为默认值），供右侧设置面板回填
    Q_PROPERTY(QString appTitle READ appTitle CONSTANT)
    Q_PROPERTY(QString initialAlias READ initialAlias CONSTANT)
    Q_PROPERTY(int initialSampleRate READ initialSampleRate CONSTANT)
    Q_PROPERTY(int initialRangeIndex READ initialRangeIndex CONSTANT)               ///< 量程下拉索引：0=±0.5V 1=±1V 2=±5V 3=±10V
    Q_PROPERTY(int initialDuration READ initialDuration CONSTANT)
    Q_PROPERTY(int initialBlockSize READ initialBlockSize CONSTANT)
    Q_PROPERTY(int initialPoll READ initialPoll CONSTANT)

public:
    explicit AcquisitionEngine(QObject* parent = nullptr);
    ~AcquisitionEngine() override;

    /** @brief 开始采集：校验面板参数后打开并配置设备、启动AI/DI、进入读循环线程。
     * @param alias 设备别名 @param sampleRate 采样率S/s @param rangeIndex 量程索引
     * @param durationSeconds 采集时长秒（0=持续） @param blockSize 每块点数 @param pollMilliseconds DI轮询间隔ms
     * @param recordCsv 是否写入CSV文件（右侧"文件存储"复选框；false=只显示/导出屏幕数据，不落盘）
     * @param simulate 模拟数据（跳过硬件，内置信号发生器：AI00=1Hz正弦±10V、AI11=0.5Hz方波±5V、AI16=缓变电流信号，其余通道微噪声） */
    Q_INVOKABLE void startSampling(const QString& alias, int sampleRate, int rangeIndex,
                                   int durationSeconds, int blockSize, int pollMilliseconds,
                                   bool recordCsv, bool simulate);
    void handleUnexpectedError(const QString& message);
    Q_INVOKABLE void stopSampling();       ///< 请求停止采集；循环收尾后自动Close设备回到待机
    /** @brief 把面板参数校验后写回EXE旁config.ini（格式与随工程分发的一致）。 @return 是否成功。 */
    Q_INVOKABLE bool saveConfig(const QString& alias, int sampleRate, int rangeIndex,
                                int durationSeconds, int blockSize, int pollMilliseconds);
    /** @brief 窗口关闭时调用：停止采集并断开设备。 @return 恒true（接受关闭）。 */
    Q_INVOKABLE bool shutdown();

    QVariantList replayChannels() const { return replayChannels_; }
    bool replayCalibrated() const { return replayCalibrated_; }
    QString state() const { return state_; }
    int recordFormat() const { return recordFormat_; }
    void setRecordFormat(int f);
    /** @brief 回放CSV：后台读文件，按原采样率经 blockReady 重放（界面实时重绘）。完成/出错经 replayFinished 回报。 */
    Q_INVOKABLE void replayCsv(const QUrl& fileUrl);
    Q_INVOKABLE void stopReplay() {
        if (state_ != QStringLiteral("replaying")) return;
        replayAbort_ = true;
        setState(QStringLiteral("stopping"));
        setStatusText(QStringLiteral("正在停止回放"));
    }
    QString configError() const { return configError_; }
    QString statusText() const { return statusText_; }
    double actualSampleRate() const { return actualRate_; }
    quint64 totalPoints() const { return totalPoints_; }
    quint64 bufferLeft() const { return bufferLeft_; }
    double receiveSpeed() const { return receiveSpeed_; }
    QString csvFile() const { return csvFile_; }
    int diMask() const { return diMask_; }
    qint64 startEpochMs() const { return startEpochMs_; }
    QString appTitle() const { return initialConfig_.appTitle; }
    QString initialAlias() const { return initialConfig_.deviceAlias; }
    int initialSampleRate() const { return int(initialConfig_.sampleRate); }
    int initialRangeIndex() const { return rangeIndex(initialConfig_.range); }
    int initialDuration() const { return int(initialConfig_.durationSeconds); }
    int initialBlockSize() const { return initialConfig_.blockSize; }
    int initialPoll() const { return initialConfig_.digitalPollMilliseconds; }

signals:
    void replayMetadataChanged();
    void recordingFailed(const QString& message);
    void stateChanged();
    void recordFormatChanged();
    void replayStarted(qint64 epochMs);   ///< 回放开始（QML 据此清空波形并设时间轴原点）
    void replayFinished(const QString& error); ///< error为空=正常结束
    void configErrorChanged();
    void statusTextChanged();
    void actualSampleRateChanged();
    void totalPointsChanged();
    void bufferLeftChanged();
    void receiveSpeedChanged();
    void csvFileChanged();
    void diMaskChanged();
    /** @brief 采集到一个数据块。firstIndex为块首样本序号，interleaved为行×32通道交错电压。 */
    void blockReady(quint64 firstIndex, double rate, const QVector<double>& interleaved);
    void samplingStarted();
    void samplingStopped(quint64 totalPoints, const QString& error);
    void errorOccurred(const QString& message);
    // 以下为循环线程发出的原始事件：自连接排队回GUI线程槽落地为属性
    void diPolled(int mask);
    void statsPolled(quint64 total, quint64 available, double speed);
    void csvFileOpened(const QString& path);
    void csvFileClosed(const QString& path, qint64 rows);

private slots:
    void applyDi(int mask);
    void applyStats(quint64 total, quint64 available, double speed);
    void applyCsvFile(const QString& path);
    void onSamplingStopped(quint64 totalPoints, const QString& error);

private:
    void samplingLoop();                      ///< 采样读循环（独立线程，真实设备）
    void emitSimBlock();
    void chunkTail(QVector<double>& block, int rows, long long firstSample, double rate); ///< 回放尾块投递                      ///< 模拟数据：产生一个数据块并走与真机相同的信号链
    void setState(const QString& state);
    void setConfigError(const QString& error);
    void setStatusText(const QString& text);
    static QString validate(const DataCollectConfig& o);           ///< 与config.ini加载相同口径的参数校验
    static int rangeIndex(double range);     ///< 量程值→下拉索引，非法值返回3（±10V）
    static double rangeValue(int index);     ///< 下拉索引→量程值
    DataCollectConfig configFrom(const QString& alias, int sampleRate, int rangeIndex,
                                 int durationSeconds, int blockSize, int pollMilliseconds) const;

    std::unique_ptr<Api> api_;               ///< 原生SDK入口（首次采集时加载）
    JY5320_DeviceHandle device_ = nullptr;   ///< 已打开的设备句柄；null=未连接
    DataCollectConfig config_{};             ///< 本次采集固化的配置
    double actualRate_ = 0;                  ///< 驱动返回的实际采样率
    qint64 startEpochMs_ = 0;                ///< 本次采集起点墙钟毫秒（AI_Start成功时记录）
    std::thread loopThread_;                 ///< 采样读循环线程
    std::atomic<bool> stopRequested_{false}; ///< 停止采集请求
    std::unique_ptr<CsvRecorder> recorder_;  ///< CSV记录器（采集期间存在）
    std::unique_ptr<BinRecorder> binRecorder_; ///< BIN记录器（recordFormat 1/2 时存在）
    int recordFormat_ = 0;                ///< 0=CSV 1=BIN 2=双写（QSettings持久化）
    std::atomic<bool> replayAbort_{false};
    std::thread replayThread_;
    QVariantList replayChannels_;
    bool replayCalibrated_ = false;
    std::vector<double> samples_;            ///< AI数据块缓冲[BlockSize,32通道]，循环内复用
    bool simEmitting_ = false;              ///< Protect synchronous stop/restart during block delivery
    QTimer simTimer_;                        ///< 模拟数据定时器（无板卡演示/自检）
    quint64 simCount_ = 0;                   ///< 模拟模式已发点数/通道
    QElapsedTimer simElapsed_;               ///< 模拟模式接收速度计时
    DataCollectConfig initialConfig_{};      ///< 启动时config.ini的初始值

    QString state_ = QStringLiteral("idle");
    QString configError_;
    QString statusText_ = QStringLiteral("待机");
    quint64 totalPoints_ = 0;
    quint64 bufferLeft_ = 0;
    double receiveSpeed_ = 0;
    QString csvFile_;
    int diMask_ = 0;
};
