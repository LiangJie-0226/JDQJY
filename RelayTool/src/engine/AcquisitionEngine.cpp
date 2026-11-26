#include "AcquisitionEngine.h"
#include "CsvRecorder.h"
#include "BinRecorder.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QSaveFile>
#include <QScopedValueRollback>
#include <QDebug>
#include <QThread>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace {
/** 量程下拉与数值的双向映射：索引0～3对应±0.5/±1/±5/±10V。 */
constexpr double kRanges[] = {0.5, 1, 5, 10};

/** @brief 配置AI任务（沿用C#版ConfigureAi）：32通道按双极性量程使能、连续模式、立即触发、采样率。
 * @param actualRate 输出驱动返回的实际采样率。 */
void configureAi(const Api& api, JY5320_DeviceHandle device, const DataCollectConfig& o, double& actualRate) {
    std::array<unsigned char, kChannelCount> channels{};
    std::array<double, kChannelCount> low{}, high{};
    std::array<JY5320_AI_BandWidth, kChannelCount> bandwidth{};
    for (int i = 0; i < kChannelCount; ++i) {
        channels[size_t(i)] = static_cast<unsigned char>(i);
        low[size_t(i)] = -o.range; high[size_t(i)] = o.range;
        bandwidth[size_t(i)] = JY5320_AI_BandWidth_25K; // 带宽沿用厂家示例25K枚举
    }
    check(api.AI_EnableChannel(device, kChannelCount, channels.data(), low.data(), high.data(), bandwidth.data()), "AI_EnableChannel");
    // 以下调用序列经代理DLL追踪C#托管包装的实机调用逐一对齐（缺项或顺序不同都可能影响驱动行为）。
    check(api.AI_SetTerminalBoard(device, JY5320_AI_Normal), "AI_SetTerminalBoard");
    check(api.AI_SetMode(device, JY5320_AI_Continuous), "AI_SetMode");
    check(api.AI_SetSampleClock(device, JY5320_AI_InternalClock, JY5320_Clock_PFI_0, 1000000.0), "AI_SetSampleClock");
    check(api.AI_SetStartTriggerType(device, JY5320_AI_Immediately), "AI_SetStartTriggerType");
    check(api.AI_SetSampleRate(device, o.sampleRate, &actualRate), "AI_SetSampleRate");
    // 托管包装Start()总会在启动前调用SetSamplesToAcquire，默认1000（连续模式也如此）。
    check(api.AI_SetSamplesToAcquire(device, 1000), "AI_SetSamplesToAcquire");
    check(api.AI_SetReTriggerCount(device, 0), "AI_SetReTriggerCount");
    check(api.AI_SetPreTriggerSamples(device, 0), "AI_SetPreTriggerSamples");
}
/** @brief 使能静态DI端口P0～P7共8个（沿用C#版CreateDigitalTask）。 */
void addDigitalLines(const Api& api, JY5320_DeviceHandle device) {
    std::array<unsigned int, kPortCount> ports{};
    for (int port = 0; port < kPortCount; ++port) ports[size_t(port)] = unsigned(port);
    check(api.DI_AddLines(device, ports.data(), kPortCount), "DI_AddLines");
}
}

// ===== CSV回放：后台线程读文件，块数据经 blockReady 走与采集完全相同的显示链路 =====
void AcquisitionEngine::replayCsv(const QUrl& fileUrl) try {
    if (state_ != QStringLiteral("idle")) return;
    if (replayThread_.joinable()) replayThread_.join();
    setState(QStringLiteral("replaying"));
    setStatusText(QStringLiteral("正在回放CSV"));
    replayAbort_=false;
    const QString path=fileUrl.toLocalFile();
    replayThread_=std::thread([this,path] {
      try {
        QFile file(path);
        const auto fail=[this](const QString& message) { emit replayFinished(message); };
        if(!file.open(QIODevice::ReadOnly|QIODevice::Text)) { fail(QStringLiteral("无法打开文件：")+path); return; }
        QString header=QString::fromUtf8(file.readLine()).trimmed();
        if(header.startsWith(QChar(0xfeff))) header.remove(0,1);
        const auto columns=header.split(',');
        if(columns.size()<3 || columns[0]!="Index" || columns[1]!="Time_s") { fail(QStringLiteral("CSV表头格式不符")); return; }
        int column[32]; std::fill(std::begin(column),std::end(column),-1);
        QVariantList channels;
        bool calibrated=false;
        for(int c=2;c<columns.size();++c) {
            bool ok=false;
            const int ch=columns[c].mid(2,2).toInt(&ok);
            const QString suffix=columns[c].mid(4);
            if(!columns[c].startsWith("AI") || !ok || ch<0 || ch>=32 || column[ch]>=0 || (!suffix.isEmpty() && suffix!="_V" && suffix!="_A")) { fail(QStringLiteral("CSV通道列无效或重复")); return; }
            column[ch]=c; channels.append(ch); calibrated=calibrated || !suffix.isEmpty();
        }
        const qint64 epoch=QDateTime::currentMSecsSinceEpoch();
        QMetaObject::invokeMethod(this,[this,epoch,channels,calibrated] {
            replayChannels_=channels; replayCalibrated_=calibrated; emit replayMetadataChanged(); emit replayStarted(epoch);
        },Qt::QueuedConnection);
        const int rowsPerBlock=1024;
        QVector<double> block(rowsPerBlock*32);
        int filled=0;
        long long firstIndex=0,previousIndex=-1,initialIndex=-1;
        double previousTime=-1,firstTime=-1,rate=0;
        QElapsedTimer elapsed; elapsed.start();
        const auto flush=[&] { if(filled) { chunkTail(block,filled,firstIndex,rate); filled=0; } };
        while(!replayAbort_ && !file.atEnd()) {
            const QString row=QString::fromUtf8(file.readLine()).trimmed();
            if(row.isEmpty()) continue;
            const auto parts=row.split(',');
            if(parts.size()!=columns.size()) { fail(QStringLiteral("CSV数据列数不符")); return; }
            bool okIndex=false,okTime=false;
            const long long index=parts[0].toLongLong(&okIndex);
            const double time=parts[1].toDouble(&okTime);
            if(!okIndex || index<0 || !okTime || !std::isfinite(time) || time<0 || (previousIndex>=0 && (index<=previousIndex || time<=previousTime))) { fail(QStringLiteral("CSV时间或样本序号无效")); return; }
            if(firstTime<0) { firstTime=time; initialIndex=index; }
            if(previousIndex>=0) {
                // Estimate across the full span, not a single rounded CSV timestamp interval.
                rate=double(index-initialIndex)/(time-firstTime);
                if(!std::isfinite(rate) || rate<=0) { fail(QStringLiteral("CSV推算采样率无效")); return; }
            }
            if(previousIndex>=0 && index!=previousIndex+1) flush();
            if(filled==0) firstIndex=index;
            for(int ch=0;ch<32;++ch) {
                double value=qQNaN();
                if(column[ch]>=0) {
                    const QString text=parts[column[ch]].trimmed(); bool ok=false; value=text.toDouble(&ok);
                    if((!ok && text.compare("nan",Qt::CaseInsensitive)!=0) || std::isinf(value)) { fail(QStringLiteral("CSV信号数值无效")); return; }
                }
                block[filled*32+ch]=value;
            }
            previousIndex=index; previousTime=time;
            ++filled;
            if(filled==rowsPerBlock) {
                const double target=(time-firstTime)*1000;
                while(!replayAbort_ && elapsed.elapsed()<target) QThread::msleep(5);
                if(!replayAbort_) flush();
            }
        }
        if(!replayAbort_) {
            const double target=previousTime<0?0:(previousTime-firstTime)*1000;
            while(!replayAbort_ && elapsed.elapsed()<target) QThread::msleep(5);
            if(!replayAbort_) flush();
        }
        if(!replayAbort_ && previousIndex<0) { fail(QStringLiteral("CSV没有有效数据")); return; }
        emit replayFinished(replayAbort_?QStringLiteral("已中止"):QString());
      } catch(const std::exception& error) { emit replayFinished(QString::fromUtf8(error.what())); }
        catch(...) { emit replayFinished(QStringLiteral("未知回放异常")); }
    });
} catch(const std::exception& error) { handleUnexpectedError(QString::fromUtf8(error.what())); }
catch(...) { handleUnexpectedError(QStringLiteral("回放线程启动失败")); }


void AcquisitionEngine::chunkTail(QVector<double>& block, int rows, long long firstSample, double rate) {
    QVector<double> chunk = block.mid(0, size_t(rows) * 32);
    const double r = rate > 0 ? rate : 10240.0;
    QMetaObject::invokeMethod(this, [this, rows, r, chunk, firstSample] {
        actualRate_=r;
        emit actualSampleRateChanged();
        emit blockReady(quint64(firstSample), r, chunk);
        emit statsPolled(quint64(firstSample)+rows,0,r);
    }, Qt::QueuedConnection);
}

void AcquisitionEngine::setRecordFormat(int f) {
    if (f < 0 || f > 2 || recordFormat_ == f) return;
    recordFormat_ = f;
    emit recordFormatChanged();
}

AcquisitionEngine::AcquisitionEngine(QObject* parent) : QObject(parent) {
    // 启动即读EXE旁data/config.ini回填右侧设置面板；读失败不退出，面板给默认值并提示错误。
    try {
        initialConfig_ = DataCollectConfig::load();
    } catch (const std::exception& e) {
        configError_ = QString::fromUtf8(e.what());
    }
    connect(this, &AcquisitionEngine::replayFinished, this, [this](const QString& error) {
        setState(QStringLiteral("idle"));
        setStatusText(error.isEmpty() ? QStringLiteral("回放已结束") : error);
    });
    connect(this,&AcquisitionEngine::recordingFailed,this,&AcquisitionEngine::handleUnexpectedError);
    // 采样循环线程只发信号，属性统一由以下排队连接在GUI线程落地（自连接按接收者线程亲和排队）。
    connect(this, &AcquisitionEngine::diPolled, this, &AcquisitionEngine::applyDi);
    connect(this, &AcquisitionEngine::statsPolled, this, &AcquisitionEngine::applyStats);
    connect(this, &AcquisitionEngine::csvFileOpened, this, &AcquisitionEngine::applyCsvFile);
    connect(this, &AcquisitionEngine::samplingStopped, this, &AcquisitionEngine::onSamplingStopped);
}

AcquisitionEngine::~AcquisitionEngine() {
    shutdown();
}

int AcquisitionEngine::rangeIndex(double range) {
    for (int i = 0; i < 4; ++i)
        if (kRanges[i] == range) return i;
    return 3;
}

double AcquisitionEngine::rangeValue(int index) {
    return (index >= 0 && index < 4) ? kRanges[index] : 10;
}

DataCollectConfig AcquisitionEngine::configFrom(const QString& alias, int sampleRate, int rangeIndex,
                                               int durationSeconds, int blockSize, int pollMilliseconds) const {
    DataCollectConfig o;
    o.deviceAlias = alias.trimmed();
    o.sampleRate = sampleRate;
    o.range = rangeValue(rangeIndex);
    o.durationSeconds = durationSeconds;
    o.blockSize = blockSize;
    o.digitalPollMilliseconds = pollMilliseconds;
    return o;
}

QString AcquisitionEngine::validate(const DataCollectConfig& o) {
    // 校验消息沿用config.ini加载（C#版Validate）的口径。
    if (o.deviceAlias.trimmed().isEmpty()) return QStringLiteral("请填写JYDM中配置的DeviceAlias。");
    if (!std::isfinite(o.sampleRate) || o.sampleRate <= 0 || o.sampleRate > 200000) return QStringLiteral("SampleRate须在0～200000之间（不含0）。");
    if (o.range != 0.5 && o.range != 1 && o.range != 5 && o.range != 10) return QStringLiteral("Range仅支持0.5、1、5、10。");
    if (!std::isfinite(o.durationSeconds) || o.durationSeconds < 0) return QStringLiteral("DurationSeconds须为非负有限数。");
    if (o.blockSize < 1 || o.blockSize > 200000) return QStringLiteral("BlockSize须在1～200000之间。");
    if (o.digitalPollMilliseconds < 1 || o.digitalPollMilliseconds > 60000) return QStringLiteral("DigitalPollMilliseconds须在1～60000之间。");
    return QString();
}

void AcquisitionEngine::setState(const QString& state) {
    if (state_ == state) return;
    state_ = state;
    emit stateChanged();
}

void AcquisitionEngine::setConfigError(const QString& error) {
    if (configError_ == error) return;
    configError_ = error;
    emit configErrorChanged();
}

void AcquisitionEngine::setStatusText(const QString& text) {
    if (statusText_ == text) return;
    statusText_ = text;
    emit statusTextChanged();
}

void AcquisitionEngine::startSampling(const QString& alias, int sampleRate, int rangeIndex,
                                     int durationSeconds, int blockSize, int pollMilliseconds,
                                     bool recordCsv, bool simulate) try {
    if (state_ != QStringLiteral("idle")) return;
    if (loopThread_.joinable()) loopThread_.join(); // 理论不可达：状态机保证上一次已收尾
    const DataCollectConfig o = configFrom(alias, sampleRate, rangeIndex, durationSeconds, blockSize, pollMilliseconds);
    if (const QString error = validate(o); !error.isEmpty()) {
        emit errorOccurred(error);
        return;
    }
    stopRequested_ = false;
    totalPoints_ = 0;
    bufferLeft_ = 0;
    receiveSpeed_ = 0;
    diMask_ = 0;
    csvFile_.clear();
    emit totalPointsChanged();
    emit bufferLeftChanged();
    emit receiveSpeedChanged();
    emit diMaskChanged();
    emit csvFileChanged();
    actualRate_ = o.sampleRate; // 模拟模式即设定值；真机由驱动返回覆盖
    if (simulate) { // 模拟数据：跳过硬件，定时器产生与真机同格式的数据块
        config_ = o;
        samples_.assign(size_t(o.blockSize) * kChannelCount, 0.0);
        if (recordCsv) {
            const QString csvDirectory = QCoreApplication::applicationDirPath() + "/csv";
            if (recordFormat_ != 1) { // CSV（0=仅CSV 2=双写）
                recorder_ = std::make_unique<CsvRecorder>(csvDirectory, actualRate_, kChannelCount);
                recorder_->onError=[this](const QString& message) { emit recordingFailed(QStringLiteral("CSV记录失败：")+message); };
                recorder_->onFileOpened = [this](const QString& path) { emit csvFileOpened(path); };
                recorder_->onFileClosed = [this](const QString& path, qint64 rows) { emit csvFileClosed(path, rows); };
            }
            if (recordFormat_ >= 1) { // BIN（1=仅BIN 2=双写）
                binRecorder_ = std::make_unique<BinRecorder>(csvDirectory, actualRate_, kChannelCount);
                binRecorder_->onError=[this](const QString& message) { emit recordingFailed(QStringLiteral("BIN记录失败：")+message); };
                binRecorder_->onFileOpened = [this](const QString& path) { emit csvFileOpened(path); };
            }
        } else {
            recorder_.reset();
        }
        startEpochMs_ = QDateTime::currentMSecsSinceEpoch();
        emit actualSampleRateChanged();
        setState(QStringLiteral("collecting"));
        emit samplingStarted();
        setStatusText(QStringLiteral("模拟采集中（无板卡）：%1 S/s/通道；%2")
            .arg(actualRate_).arg(recorder_ ? QStringLiteral("CSV每5秒滚动一个文件") : QStringLiteral("文件存储未开启")));
        simCount_ = 0;
        simElapsed_.start();
        connect(&simTimer_, &QTimer::timeout, this, &AcquisitionEngine::emitSimBlock);
        simTimer_.start(int(1000.0 * o.blockSize / actualRate_));
        return;
    }
    try {
        if (!api_) {
            api_ = std::make_unique<Api>();
            api_->load();
        }
        JY5320_DeviceHandle device = nullptr;
        check(api_->OpenByAliasName(o.deviceAlias.toUtf8().constData(), &device), "OpenByAliasName");
        device_ = device;
        config_ = o;
        double rate = 0;
        configureAi(*api_, device_, config_, rate);
        // 采样率以驱动实际返回值为准（驱动可能调整请求值），后续时长与统计均按它计算。
        if (!std::isfinite(rate) || rate <= 0) throw std::runtime_error("驱动返回无效采样率。");
        addDigitalLines(*api_, device_);
        actualRate_ = rate;
        emit actualSampleRateChanged();
        stopRequested_ = false;
        totalPoints_ = 0;
        bufferLeft_ = 0;
        receiveSpeed_ = 0;
        diMask_ = 0;
        csvFile_.clear();
        emit totalPointsChanged();
        emit bufferLeftChanged();
        emit receiveSpeedChanged();
        emit diMaskChanged();
        emit csvFileChanged();
        // CSV记录（可选，右侧"文件存储"复选框）：单独一个后台线程写盘，按采集时间每5秒滚动一个文件。
        if (recordCsv) {
            const QString csvDirectory = QCoreApplication::applicationDirPath() + "/csv";
            if (recordFormat_ != 1) { // CSV（0=仅CSV 2=双写）
                recorder_ = std::make_unique<CsvRecorder>(csvDirectory, actualRate_, kChannelCount);
                recorder_->onError=[this](const QString& message) { emit recordingFailed(QStringLiteral("CSV记录失败：")+message); };
                recorder_->onFileOpened = [this](const QString& path) { emit csvFileOpened(path); };
                recorder_->onFileClosed = [this](const QString& path, qint64 rows) { emit csvFileClosed(path, rows); };
            }
            if (recordFormat_ >= 1) { // BIN（1=仅BIN 2=双写）
                binRecorder_ = std::make_unique<BinRecorder>(csvDirectory, actualRate_, kChannelCount);
                binRecorder_->onError=[this](const QString& message) { emit recordingFailed(QStringLiteral("BIN记录失败：")+message); };
                binRecorder_->onFileOpened = [this](const QString& path) { emit csvFileOpened(path); };
            } // GUI下不再走stdout，避免IDE输出窗GBK乱码
        } else {
            recorder_.reset(); // 未勾选文件存储：只显示与屏幕导出，不落盘
        }
        samples_.assign(size_t(config_.blockSize) * kChannelCount, 0.0);
        check(api_->DI_Start(device_), "DI_Start");
        check(api_->AI_Start(device_), "AI_Start");
        startEpochMs_ = QDateTime::currentMSecsSinceEpoch(); // 波形X轴绝对时间的零点
    } catch (const std::exception& e) {
        if (device_) {
            int code = api_->DI_Stop(device_); // DI可能已启动；AI_Start失败前不会有AI任务
            if (code) emit errorOccurred(QStringLiteral("DI_Stop失败，原生错误码=%1").arg(code));
            api_->Close(device_); // 打开或启动失败，直接关闭，回到待机
            device_ = nullptr;
        }
        recorder_.reset();
        binRecorder_.reset();
        emit errorOccurred(QString::fromUtf8(e.what()));
        return;
    }
    setState(QStringLiteral("collecting"));
    emit samplingStarted();
    char text[192];
    std::snprintf(text, sizeof text, "已连接并启动：驱动返回采样率 %.17g S/s/通道；每块 %d 点（%.3f ms）%s",
                  actualRate_, config_.blockSize, 1000.0 * config_.blockSize / actualRate_,
                  recorder_ ? "；CSV每5秒滚动一个文件" : "；文件存储未开启");
    setStatusText(QString::fromUtf8(text));
    loopThread_ = std::thread(&AcquisitionEngine::samplingLoop, this);
} catch(const std::exception& error) { handleUnexpectedError(QString::fromUtf8(error.what())); }
catch(...) { handleUnexpectedError(QStringLiteral("未知采集启动异常")); }


void AcquisitionEngine::emitSimBlock() try {
    if(simEmitting_) return;
    QScopedValueRollback<bool> emitting(simEmitting_,true);
    if(stopRequested_.load()) {
        simTimer_.stop();
        disconnect(&simTimer_,&QTimer::timeout,this,&AcquisitionEngine::emitSimBlock);
        emit samplingStopped(simCount_,QString());
        return;
    }
    // 50 Hz AC on every analog input; paired current channels lag voltage by 30 degrees.
    const int blockSize = config_.blockSize;
    const double rate = actualRate_;
    const double t0 = double(simCount_) / rate;
    for (int row = 0; row < blockSize; ++row) {
        const double t = t0 + row / rate;
        const size_t base = size_t(row) * kChannelCount;
        for (int ch = 0; ch < kChannelCount; ++ch) {
            const int local = ch % 16;
            const double frequency = 50.0;
            const double phase = local * M_PI / 12 - (ch >= 16 ? M_PI / 6 : 0);
            const double amplitude = ch == 0 ? 10.0 : ch < 16 ? 3.0 + local * 0.35 : (1.0 + local * 0.15) / 1000.0;
            samples_[base + ch] = amplitude * std::sin(2 * M_PI * frequency * t + phase);
        }
    }
    if (recorder_) recorder_->enqueue(samples_.data(), blockSize, static_cast<long long>(simCount_));
    if (binRecorder_) binRecorder_->enqueue(samples_.data(), blockSize, static_cast<long long>(simCount_));
    {   // 与真机完全相同的信号链：波形/统计/趋势都由这一路驱动
        QVector<double> block(int(blockSize) * kChannelCount);
        std::copy(samples_.begin(), samples_.begin() + block.size(), block.begin());
        emit blockReady(simCount_, rate, block);
    }
    simCount_ += blockSize;
    {   // Simulate every DI line (8 ports, 2 lines each) with a distinct period.
        const double tNow = double(simCount_) / rate;
        int mask = 0;
        for (int line = 0; line < kPortCount * kLinesPerPort; ++line) {
            const double period = 1.0 + line * 0.25;
            if (std::fmod(tNow, period) < period * 0.5) mask |= 1 << line;
        }
        applyDi(mask);
    }
    totalPoints_ = simCount_;
    emit totalPointsChanged();
    const double seconds = simElapsed_.elapsed() / 1000.0;
    if (seconds >= 1.0) emit statsPolled(simCount_, 0, simCount_ / seconds);
    if (config_.durationSeconds > 0 && simCount_ / rate >= quint64(config_.durationSeconds)) {
        simTimer_.stop();
        disconnect(&simTimer_, &QTimer::timeout, this, &AcquisitionEngine::emitSimBlock);
        emit samplingStopped(simCount_, QString());
        return;
    }
    if (stopRequested_.load()) {
        simTimer_.stop();
        disconnect(&simTimer_, &QTimer::timeout, this, &AcquisitionEngine::emitSimBlock);
        emit samplingStopped(simCount_, QString());
    }
} catch(const std::exception& error) { handleUnexpectedError(QString::fromUtf8(error.what())); }
catch(...) { handleUnexpectedError(QStringLiteral("未知模拟采集异常")); }


void AcquisitionEngine::handleUnexpectedError(const QString& message) {
    qCritical().noquote()<<"Operation aborted:"<<message;
    setStatusText(QStringLiteral("操作失败：")+message);
    stopRequested_=true;
    if(state_==QStringLiteral("replaying")) {
        if(replayThread_.joinable()) stopReplay();
        else setState(QStringLiteral("idle"));
    } else if(state_==QStringLiteral("collecting") || state_==QStringLiteral("stopping")) {
        const bool simulated=simTimer_.isActive();
        simTimer_.stop();
        disconnect(&simTimer_,&QTimer::timeout,this,&AcquisitionEngine::emitSimBlock);
        if(loopThread_.joinable()) setState(QStringLiteral("stopping"));
        else {
            if(device_) { api_->AI_Stop(device_); api_->DI_Stop(device_); }
            onSamplingStopped(simulated?simCount_:totalPoints_,message);
        }
    } else {
        simTimer_.stop();
        recorder_.reset(); binRecorder_.reset();
        if(device_ && !loopThread_.joinable()) {
            api_->AI_Stop(device_); api_->DI_Stop(device_);
            api_->Close(device_); device_=nullptr;
        }
    }
    emit errorOccurred(message);
}

void AcquisitionEngine::stopSampling() {
    if (state_ != QStringLiteral("collecting")) return;
    stopRequested_ = true; // 循环线程/模拟定时器收尾后经samplingStopped回报，届时回待机
    setState(QStringLiteral("stopping")); // 必须先置stopping：模拟路径emitSimBlock会同步走samplingStopped→idle
    if (simTimer_.isActive() && !simEmitting_) emitSimBlock(); // 模拟模式立即触发一次收尾判定，避免等下一个tick
}

void AcquisitionEngine::samplingLoop() {
    // elapsed：本次采集计时；idle：距最近一次读到数据的空闲计时，用于超时判定。
    QElapsedTimer elapsed, idle;
    elapsed.start();
    idle.start();
    quint64 count = 0;
    double nextDigitalPoll = 0, nextReport = 0;
    std::array<std::array<bool, kLinesPerPort>, kPortCount> states{};
    const int blockSize = config_.blockSize;
    const double rate = actualRate_;
    QString error;
    try {
        while (!stopRequested_.load() && (config_.durationSeconds == 0 || elapsed.elapsed() / 1000.0 < config_.durationSeconds)) {
            // 各端口依次读取；读取时刻是主机轮询时间，不能当作AI采样时刻。
            if (elapsed.elapsed() >= nextDigitalPoll) {
                for (int port = 0; port < kPortCount; ++port)
                    check(api_->DI_ReadSinglePoint(device_, states[size_t(port)].data(), port), "DI_ReadSinglePoint");
                int mask = 0;
                for (int port = 0; port < kPortCount; ++port)
                    for (int line = 0; line < kLinesPerPort; ++line)
                        if (states[size_t(port)][size_t(line)]) mask |= 1 << (port * kLinesPerPort + line);
                emit diPolled(mask);
                // 轮询间隔按本次读取完成时刻计算，保证两次轮询至少相隔DigitalPollMilliseconds。
                nextDigitalPoll = double(elapsed.elapsed()) + config_.digitalPollMilliseconds;
            }
            unsigned long long available = 0, transferred = 0; bool overrun = false;
            check(api_->AI_CheckBufferStatus(device_, &available, &transferred, &overrun), "AI_CheckBufferStatus");
            // 原生API特有护栏：溢出即数据连续性失效，立即停止。
            if (overrun) throw std::runtime_error("缓冲溢出，数据连续性已失效，停止采集");
            if (available < static_cast<unsigned long long>(blockSize)) {
                // 空闲门限取max(10秒, 块时长×3+5秒)，超时视为设备或网络异常。
                if (idle.elapsed() / 1000.0 > std::max(10.0, blockSize / rate * 3 + 5))
                    throw std::runtime_error("等待完整采样块超时，请检查设备及网络。");
                QThread::msleep(10); // 数据未凑齐一块，短睡让出CPU后再查
                continue;
            }
            unsigned actual = 0;
            // 超时单位实为毫秒：托管包装默认10000、C#版传1000（头文件"微秒"注释与实测不符）。
            check(api_->AI_ReadData(device_, samples_.data(), blockSize, 1000, &actual), "AI_ReadData");
            // 本驱动版本（设备0x5323）的actualReadLength恒返回0（C#包装同样忽略该出参）：
            // rc=0即按请求块数采信，仅用available做读取门槛。
            actual = static_cast<unsigned>(blockSize);
            idle.restart();
            if (recorder_) recorder_->enqueue(samples_.data(), int(actual), static_cast<long long>(count)); // 先入队再累加：count恰为本块首样本序号
            if (binRecorder_) binRecorder_->enqueue(samples_.data(), int(actual), static_cast<long long>(count));
            {   // 供波形图绘制：整块拷贝一次经排队信号送GUI线程，循环侧缓冲随即复用。
                QVector<double> block(int(actual) * kChannelCount);
                std::copy(samples_.begin(), samples_.begin() + block.size(), block.begin());
                emit blockReady(count, rate, block);
            }
            count += actual;
            const double secondsReceived = elapsed.elapsed() / 1000.0;
            if (secondsReceived >= nextReport) { // 每秒汇报一次接收统计
                nextReport = secondsReceived + 1;
                emit statsPolled(count, available, count / secondsReceived);
            }
        }
        // 正常停止却一个整块都没读到，按错误上报而不是静默结束。
        if (count == 0 && !stopRequested_.load()) throw std::runtime_error("采集时长内未收到完整采样块。");
    } catch (const std::exception& e) {
        error = QString::fromUtf8(e.what());
    } catch(...) {
        error = QStringLiteral("未知采集线程异常，已停止采集");
    }
    // 收尾顺序沿用C#版：AI→DI停止；设备关闭在GUI线程的onSamplingStopped里执行。
    if (int code = api_->AI_Stop(device_))
        emit errorOccurred(QStringLiteral("AI_Stop失败，原生错误码=%1").arg(code));
    if (int code = api_->DI_Stop(device_))
        emit errorOccurred(QStringLiteral("DI_Stop失败，原生错误码=%1").arg(code));
    emit samplingStopped(count, error);
}

void AcquisitionEngine::onSamplingStopped(quint64 count, const QString& error) {
    totalPoints_ = count;
    emit totalPointsChanged();
    simTimer_.stop();
    disconnect(&simTimer_, &QTimer::timeout, this, &AcquisitionEngine::emitSimBlock);
    if (loopThread_.joinable()) loopThread_.join();
    recorder_.reset(); // 停采后收尾记录器：排空队列并关闭当前文件
    binRecorder_.reset();
    if (device_) {     // shutdown路径已Close置空时不再重复关闭
        int code = api_->Close(device_);
        device_ = nullptr;
        if (code) emit errorOccurred(QStringLiteral("Close失败，原生错误码=%1").arg(code));
    }
    setState(QStringLiteral("idle"));
    setStatusText(error.isEmpty()
        ? QStringLiteral("采集结束：%1 点/通道，设备已断开；未读取尾块不计入。").arg(count)
        : QStringLiteral("采集中止：%1").arg(error));
    if (!error.isEmpty()) emit errorOccurred(error);
}

void AcquisitionEngine::applyDi(int mask) {
    if (diMask_ == mask) return;
    diMask_ = mask;
    emit diMaskChanged();
}

void AcquisitionEngine::applyStats(quint64 total, quint64 available, double speed) {
    if (totalPoints_ != total) { totalPoints_ = total; emit totalPointsChanged(); }
    if (bufferLeft_ != available) { bufferLeft_ = available; emit bufferLeftChanged(); }
    if (receiveSpeed_ != speed) { receiveSpeed_ = speed; emit receiveSpeedChanged(); }
}

void AcquisitionEngine::applyCsvFile(const QString& path) {
    if (csvFile_ == path) return;
    csvFile_ = path;
    emit csvFileChanged();
}

bool AcquisitionEngine::saveConfig(const QString& alias, int sampleRate, int rangeIndex,
                                  int durationSeconds, int blockSize, int pollMilliseconds) {
    const DataCollectConfig o = configFrom(alias, sampleRate, rangeIndex, durationSeconds, blockSize, pollMilliseconds);
    if (const QString error = validate(o); !error.isEmpty()) {
        setConfigError(error);
        emit errorOccurred(error);
        return false;
    }
    QSaveFile file(ConfigPaths::filePath(QStringLiteral("config.ini")));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        setConfigError(QStringLiteral("无法写入data/config.ini：") + file.errorString());
        return false;
    }
    const QString text = QStringLiteral("AppTitle=%1\n").arg(initialConfig_.appTitle) + QStringLiteral(
        "# JY5323采集配置（顶层 键=值，缺失项按默认值；重复/未知/越界项拒绝启动）\n"
        "# DeviceAlias：JYDM设备别名，AI与DI共用\n"
        "DeviceAlias=%1\n"
        "# SampleRate：AI每通道采样率S/s，范围(0,200000]\n"
        "SampleRate=%2\n"
        "# Range：AI双极性量程V，仅支持0.5、1、5、10\n"
        "Range=%3\n"
        "# DurationSeconds：采集时长秒，0=持续\n"
        "DurationSeconds=%4\n"
        "# BlockSize：每通道每块点数，1～200000\n"
        "BlockSize=%5\n"
        "# DigitalPollMilliseconds：DI软件轮询最小间隔ms（1～60000），非固定周期，与AI不同步\n"
        "DigitalPollMilliseconds=%6\n")
        .arg(o.deviceAlias).arg(o.sampleRate).arg(o.range).arg(o.durationSeconds).arg(o.blockSize).arg(o.digitalPollMilliseconds);
    if (file.write(text.toUtf8()) != text.toUtf8().size()) {
        setConfigError(QStringLiteral("写入config.ini不完整。"));
        return false;
    }
    if(!file.commit()) { setConfigError(QStringLiteral("配置保存提交失败：")+file.errorString()); return false; }
    setConfigError(QString());
    setStatusText(QStringLiteral("配置已保存到data/config.ini。"));
    return true;
}

bool AcquisitionEngine::shutdown() {
    replayAbort_ = true;
    if (replayThread_.joinable()) replayThread_.join();
    simTimer_.stop();
    disconnect(&simTimer_, &QTimer::timeout, this, &AcquisitionEngine::emitSimBlock);
    if (state_ == QStringLiteral("collecting") || state_ == QStringLiteral("stopping")) {
        stopRequested_ = true;
        if (loopThread_.joinable()) loopThread_.join(); // 循环收尾含AI/DI停止；最长一次读超时约1秒
    }
    if (loopThread_.joinable()) loopThread_.join();
    recorder_.reset();
    binRecorder_.reset();
    if (device_) {
        int code = api_->Close(device_);
        device_ = nullptr;
        if (code) emit errorOccurred(QStringLiteral("Close失败，原生错误码=%1").arg(code));
    }
    return true;
}
