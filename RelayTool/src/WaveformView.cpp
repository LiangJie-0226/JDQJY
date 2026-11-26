#include "WaveformView.h"
#include "NativeApi.h"
#include <QtConcurrent>
#include <QQuickWindow>
#include <QCoreApplication>
#include <QCursor>
#include <QFile>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QString>
#include <QStringList>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <cstring>

/// 示波器风格配色与常量
namespace {
const QColor kGridColor = QColor(0x1c, 0x2b, 0x1c);
const QColor kBgColor = QColor(0x0a, 0x12, 0x0a);
const QColor kAxisColor = QColor(0x3d, 0x5a, 0x3d);
const QColor kTextColor = QColor(0xb8, 0xe6, 0xc0);
const QColor kCursorColor = QColor(0xff, 0xd1, 0x66);
const QColor kRmsColor = QColor(0x64, 0xc7, 0xe8);     ///< 趋势线2青
const QColor kVppColor = QColor(0xff, 0xb7, 0x4d);     ///< 趋势线3橙
constexpr double kRetentionSeconds = 60.0;
constexpr double kZoomStep = 1.25;
const QColor kPalette[8] = {           ///< 通道配色（按通道号循环）
    QColor(0x00, 0xe6, 0x76), QColor(0x64, 0xc7, 0xe8), QColor(0xff, 0xd1, 0x66), QColor(0xff, 0x9e, 0x64),
    QColor(0xce, 0x93, 0xd8), QColor(0x64, 0x78, 0xd8), QColor(0xe5, 0x73, 0x73), QColor(0xb0, 0xbe, 0xc5),
};
}

WaveformView::WaveformView(QQuickItem* parent) : QQuickPaintedItem(parent), cal_(this), alarm_(this) {
    setAntialiasing(true);
    setAcceptHoverEvents(true);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton);
    setCursor(QCursor(Qt::CrossCursor));
    for (int i = 0; i < 32; ++i) { enabled_[i] = false; lastRaw_[i] = 0; }
    enabled_[0] = true; // 默认只看AI00（电压1）
    activeCount_ = 1;
    connect(&cal_, &ChannelCalibration::calibrationChanged, this, &WaveformView::calibrationChanged);
    connect(&alarm_, &AlarmEngine::eventsChanged, this, &WaveformView::alarmEventsChanged);
    connect(&alarm_, &AlarmEngine::activeChanged, this, [this]() {
        emit alarmActiveChanged();
        update(); // 图例红闪跟随
    });
}

void WaveformView::refreshTranslations() {
    staticKey_.clear();
    emit alarmEventsChanged(); emit alarmActiveChanged();
    update();
}

WaveformView::~WaveformView() { pendingExports_.waitForFinished(); }

QColor WaveformView::channelColor(int channel) const {
    return kPalette[channel % 8];
}

QString WaveformView::channelName(int channel) {
    return ChannelCalibration::channelName(channel);
}

QString WaveformView::channelLegend() const {
    QStringList parts;
    for (int ch = 0; ch < 32; ++ch)
        if (enabled_[ch]) parts << channelName(ch);
    return parts.join(QStringLiteral(" "));
}

// ===== 多路信号 API =====

bool WaveformView::setChannelEnabled(int channel, bool on) {
    if (channel < 0 || channel >= 32) return false;
    if (enabled_[channel] == on) return true;
    const int previousMain = mainChannel_;
    if (on && activeCount_ >= kMaxChannels) return false; // 超出同屏路数上限
    enabled_[channel] = on;
    hidden_[channel] = false;
    activeCount_ += on ? 1 : -1;
    if (on && !enabled_[mainChannel_]) mainChannel_ = channel;
    if (!on) {
        frozenSeries_[channel].clear();
        series_[channel].clear(); // 关闭即释放；重开从当前时刻重新积累
        if (mainChannel_ == channel) {
            for (int ch = 0; ch < 32; ++ch)
                if (enabled_[ch]) { mainChannel_ = ch; break; }
        }
        if (vRef_ == channel) vRef_ = -1;
        if (iRef_ == channel) iRef_ = -1;
    }
    if (previousMain != mainChannel_) emit mainChannelChanged();
    specTimer_.invalidate(); currentBoundsDirty_=true;
    resetStatsEngine(true); // 统计/趋势对象可能变化
    resetTrend();
    update();
    return true;
}

bool WaveformView::channelEnabled(int channel) const {
    return channel >= 0 && channel < 32 && enabled_[channel];
}

void WaveformView::setMainChannel(int channel) {
    if (channel < 0 || channel >= 32 || !enabled_[channel] || mainChannel_ == channel) return;
    mainChannel_ = channel;
    emit mainChannelChanged();
    specTimer_.invalidate(); currentBoundsDirty_=true;
    resetStatsEngine(true);
    resetTrend();
    update();
}

void WaveformView::setRefs(int voltageChannel, int currentChannel) {
    if (voltageChannel < -1 || voltageChannel >= 32 || (voltageChannel >= 0 && !enabled_[voltageChannel])) voltageChannel = -1;
    if (currentChannel < -1 || currentChannel >= 32 || (currentChannel >= 0 && !enabled_[currentChannel])) currentChannel = -1;
    if (voltageChannel == currentChannel) currentChannel = -1;
    if (voltageChannel == vRef_ && currentChannel == iRef_) return;
    vRef_ = voltageChannel;
    iRef_ = currentChannel;
    yAuto_ = true;
    specTimer_.invalidate(); currentBoundsDirty_=true;
    resetStatsEngine(true);
    resetTrend();
    update();
}

// ===== 通道线性校准 y = k·x + b（模型在 ChannelCalibration，这里负责视图联动） =====

void WaveformView::setCalibration(int channel, double k, double b) {
    if (channel < 0 || channel >= 32 || !std::isfinite(k) || !std::isfinite(b) || k <= 0) return;
    if (cal_.k(channel) == k && cal_.b(channel) == b) return;
    frozenSeries_[channel].clear();
    specTimer_.invalidate(); currentBoundsDirty_=true;
    series_[channel].clear(); // 校准变化，该路历史作废（新数据按新系数）
    cal_.set(channel, k, b);  // 内部变化时经 connect 转发 calibrationChanged
    resetStatsEngine(true);
    resetTrend();
    update();
}

void WaveformView::resetCalibration(int channel) {
    if (channel < 0) {
        for (int i = 0; i < 32; ++i) { series_[i].clear(); frozenSeries_[i].clear(); }
    } else if (channel < 32) {
        series_[channel].clear(); frozenSeries_[channel].clear();
    }
    cal_.reset(channel);
    resetStatsEngine(true);
    resetTrend();
    update();
}

// ===== 属性 =====

void WaveformView::setRange(double range) {
    if (!std::isfinite(range) || range <= 0 || std::abs(range_ - range) < 1e-9) return;
    range_ = range;
    update();
    emit rangeChanged();
}

void WaveformView::setWindowSeconds(double seconds) {
    if (!std::isfinite(seconds) || seconds <= 0 || seconds > 3600 || std::abs(windowSeconds_ - seconds) < 1e-9) return;
    windowSeconds_ = seconds;
    if (frozen_) freezeT0_ = freezeT1_ - seconds;
    else follow_ = true;
    specTimer_.invalidate(); currentBoundsDirty_=true;
    statsDirty_ = true;
    update();
    emit windowSecondsChanged();
}

void WaveformView::setStartEpochMs(qint64 epochMs) {
    if (startEpochMs_ == epochMs) return;
    startEpochMs_ = epochMs;
    update();
    emit startEpochMsChanged();
}

void WaveformView::setFrozen(bool frozen) {
    if (frozen_ == frozen) return;
    if (frozen) {
        timeRange(freezeT0_, freezeT1_);
        for (int ch=0; ch<32; ++ch) frozenSeries_[ch] = series_[ch];
        frozenTrend_ = trend_;
    } // 捕获须在置位前：置位后timeRange走frozen分支会返回旧窗口（初始0..30s，数据超出后冻结即空白）
    else follow_ = true; // Run：恢复实时跟随（示波器Run语义；⟲/双击/右键同效）
    frozen_ = frozen;
    if (!frozen) { for (auto& series : frozenSeries_) series.clear(); resetStatsEngine(true); }
    specTimer_.invalidate(); currentBoundsDirty_=true;
    statsDirty_ = true;
    update();
    emit frozenChanged();
}

void WaveformView::setCursorsVisible(bool visible) {
    if (cursorsVisible_ == visible) return;
    cursorsVisible_ = visible;
    statsDirty_ = true;
    specTimer_.invalidate(); currentBoundsDirty_=true;
    if (visible) statsDirty_ = true;
    else if (statsWindow_ > 0) resetStatsEngine(true); // 游标期间固定窗引擎未喂数，重灌
    update();
    emit cursorsVisibleChanged();
}

void WaveformView::setStatsWindow(double seconds) {
    if (!std::isfinite(seconds) || seconds < 0 || std::abs(statsWindow_ - seconds) < 1e-9) return;
    statsWindow_ = seconds;
    if (seconds == 0 && trendMode_) setTrendMode(false);
    specTimer_.invalidate(); currentBoundsDirty_=true; // 频谱窗口口径变化，立即重算
    resetStatsEngine(true);
    resetTrend();
    update();
    emit statsWindowChanged();
}

void WaveformView::setTrendMode(bool mode) {
    if (mode && statsWindow_ == 0) return;
    if (mode && cursorsVisible_) setCursorsVisible(false);
    if (trendMode_ == mode) return;
    trendMode_ = mode;
    if (mode && spectrumMode_) { spectrumMode_ = false; emit spectrumModeChanged(); }
    update();
    emit trendModeChanged();
}

void WaveformView::setSpectrumWindow(int window) {
    if (window<0 || window>1 || spectrumWindow_==window) return;
    spectrumWindow_=window;
    specTimer_.invalidate();
    update();
    emit spectrumWindowChanged();
}

void WaveformView::setSpectrumMode(bool mode) {
    if (spectrumMode_ == mode) return;
    spectrumMode_ = mode;
    if (mode && trendMode_) { trendMode_ = false; emit trendModeChanged(); }
    if (mode) specTimer_.invalidate(); // 进入频谱立即重算，不等节流间隔
    currentBoundsDirty_=true;
    update();
    emit spectrumModeChanged();
}

void WaveformView::setAlarmConfig(int channel, bool enable, double low, double high, double deadband, int delayBlocks) {
    AlarmEngine::Config c;
    c.enable = enable;
    c.low = low;
    c.high = high;
    c.deadband = deadband;
    c.delayBlocks = delayBlocks;
    alarm_.setConfig(channel, c);
    update();
}

void WaveformView::armTrigger(int edge, double level, int preTriggerPercent) {
    trigEdge_ = edge == 1 ? 1 : 0;
    if (!std::isfinite(level)) return;
    trigLevel_ = level;
    trigPre_ = qBound(0, preTriggerPercent, 95);
    triggerArmed_ = true;
    emit triggerArmedChanged();
    update();
}

QVariantList WaveformView::alarmConfig(int channel) const {
    const AlarmEngine::Config c = alarm_.config(channel);
    return QVariantList{c.enable, c.low, c.high, c.deadband, c.delayBlocks};
}

void WaveformView::setTimeBase(int mode) {
    const int m = mode == TimeRelative ? TimeRelative : mode == TimeSamples ? TimeSamples : TimeAbsolute;
    if (timeBase_ == m) return;
    timeBase_ = m;
    update();
    emit timeBaseChanged();
}

QString WaveformView::timeLabel(double seconds) const {
    if (startEpochMs_ > 0)
        return QDateTime::fromMSecsSinceEpoch(startEpochMs_ + qRound64(seconds * 1000.0)).time().toString(QStringLiteral("hh:mm:ss.zzz"));
    const double span = windowSeconds_;
    const int decimals = span >= 10 ? 0 : span >= 1 ? 1 : span >= 0.1 ? 2 : 3;
    return QString::number(seconds, 'f', decimals);
}

QString WaveformView::tickLabel(double relSec, double step, int digits) const {
    // 样本点数模式：标签=全局样本序号（刻度已在drawAxes按1-2-5点数吸附，整数无需小数）
    if (timeBase_ == TimeSamples && lastRate_ > 0)
        return QString::number(qRound64(relSec * lastRate_));
    // 相对模式（或尚无采集起点）：T+xx.xs，刻度已吸附在相对整值上
    if (timeBase_ == TimeRelative || startEpochMs_ <= 0)
        return QStringLiteral("T+") + QString::number(relSec, 'f', digits) + QLatin1Char('s');
    const double absSec = startEpochMs_ / 1000.0 + relSec;
    if (step >= 3600.0) // 跨小时大窗口：带日期
        return QDateTime::fromSecsSinceEpoch(qRound64(absSec)).toString(QStringLiteral("MM-dd hh:mm"));
    // 微秒级量化后拆分，避免 0.999… 浮点进位错位；digits 可至6（缩放到10µs级）
    qint64 us = qRound64(absSec * 1e6);
    const qint64 resUs = qint64(qPow(10.0, 6 - qMin(6, digits)));
    if (resUs > 1) us = us / resUs * resUs;
    QString s = QDateTime::fromMSecsSinceEpoch(us / 1000).time().toString(QStringLiteral("hh:mm:ss"));
    if (digits > 0)
        s += QLatin1Char('.') + QString::number(us % 1000000).rightJustified(6, QLatin1Char('0')).left(digits);
    return s;
}

QString WaveformView::axisTimeText(double relSec) const {
    if (timeBase_ == TimeSamples && lastRate_ > 0)
        return QStringLiteral("i=") + QString::number(qRound64(relSec * lastRate_));
    if (timeBase_ == TimeRelative || startEpochMs_ <= 0)
        return QStringLiteral("T+") + QString::number(relSec, 'f', 3) + QLatin1Char('s');
    return timeLabel(relSec);
}

void WaveformView::clear() {
    for (int ch=0; ch<32; ++ch) { series_[ch].clear(); frozenSeries_[ch].clear(); lastRaw_[ch]=0; }
    frozenTrend_.reset();
    lastRate_ = 0;
    mouseUngrabEvent();
    hovering_ = false;
    disarmTrigger();
    resetView();
    resetStatsEngine(false);
    resetTrend();
    specMag_.clear(); specHarm_.clear(); specNIn_=specNfft_=0;
    specF0_=specVrms_=specThd_=0;
    specTimer_.invalidate(); currentBoundsDirty_=true;
    staticLayer_ = QPixmap();
    update();
}

// ===== 测量统计：固定窗增量引擎 =====

void WaveformView::resetStatsEngine(bool reseed) {
    statEngine_.reset();
    mN_ = 0;
    mMin_=mMax_=mMean_=mRms_=mVpp_=mVrms_=mIrms_=mP_=mS_=mPF_=0;
    statsDirty_ = true;
    if (!reseed || series_[mainChannel_].isEmpty() || statsWindow_ <= 0) return;
    const RingBuffer<QPointF>& main = series_[mainChannel_];
    const double tCut = main.last().x() - statsWindow_;
    // 三序列按时间对齐重灌（主/电压基准/电流基准可能启用时刻不同）
    int iv = 0, ii = 0;
    const RingBuffer<QPointF>& vs = vRef_ >= 0 ? series_[vRef_] : main;
    const RingBuffer<QPointF>& is = iRef_ >= 0 ? series_[iRef_] : main;
    for (const QPointF& p : main) {
        if (p.x() < tCut || !std::isfinite(p.y())) continue;
        while (iv < vs.size() && vs[iv].x() < p.x()) ++iv;
        while (ii < is.size() && is[ii].x() < p.x()) ++ii;
        const double v = (vRef_ >= 0 && iv < vs.size() && std::abs(vs[iv].x()-p.x())<1e-9 && std::isfinite(vs[iv].y())) ? vs[iv].y() : 0; // 序列更短（后启用）时按0累计
        const double i = (iRef_ >= 0 && ii < is.size() && std::abs(is[ii].x()-p.x())<1e-9 && std::isfinite(is[ii].y())) ? is[ii].y() : 0;
        statEngine_.push(p.x(), p.y(), v, i);
    }
    statEngine_.evictBefore(tCut);
    recomputeStats();
}

void WaveformView::recomputeStats() {
    mN_ = 0;
    mMin_=mMax_=mMean_=mRms_=mVpp_=mVrms_=mIrms_=mP_=mS_=mPF_=0;
    const RingBuffer<QPointF>& main = displaySeries(mainChannel_);
    const RingBuffer<QPointF>& vs = vRef_ >= 0 ? displaySeries(vRef_) : main;
    const RingBuffer<QPointF>& is = iRef_ >= 0 ? displaySeries(iRef_) : main;
    if (cursorsVisible_ || frozen_) { // 游标区间：三序列按时间对齐扫描
        double t0, t1;
        if (cursorsVisible_) { t0=timeAt(cursorX(0)); t1=timeAt(cursorX(1)); }
        else {
            timeRange(t0,t1);
            if (!main.isEmpty()) t1=std::min(t1,main.last().x());
            if (statsWindow_ > 0) t0=std::max(t0,t1-statsWindow_);
        }
        if (!cursorsVisible_ && t1<t0) { statsDirty_=false; return; }
        if (t0 > t1) std::swap(t0, t1);
        double mn = qInf(), mx = -qInf(), s = 0, ss = 0, sv = 0, ssv = 0, si = 0, ssi = 0, sp = 0;
        qint64 n = 0;
        int iv = 0, ii = 0;
        for (const QPointF& p : main) {
            if (p.x() < t0 || !std::isfinite(p.y())) continue;
            if (p.x() > t1) break;
            while (iv < vs.size() && vs[iv].x() < p.x()) ++iv;
            while (ii < is.size() && is[ii].x() < p.x()) ++ii;
            const double v = (vRef_ >= 0 && iv < vs.size() && std::abs(vs[iv].x()-p.x())<1e-9 && std::isfinite(vs[iv].y())) ? vs[iv].y() : 0;
            const double i = (iRef_ >= 0 && ii < is.size() && std::abs(is[ii].x()-p.x())<1e-9 && std::isfinite(is[ii].y())) ? is[ii].y() : 0;
            mn = std::min(mn, p.y()); mx = std::max(mx, p.y());
            s += p.y(); ss += p.y() * p.y();
            sv += v; ssv += v * v; si += i; ssi += i * i; sp += v * i;
            ++n;
        }
        if (n > 0) {
            mMin_ = mn; mMax_ = mx; mMean_ = s / n; mRms_ = std::sqrt(ss / n); mN_ = n;
            mVrms_ = std::sqrt(ssv / n); mIrms_ = std::sqrt(ssi / n); mP_ = sp / n;
            mS_ = mVrms_ * mIrms_; mPF_ = mS_ > 1e-12 ? mP_ / mS_ : 0;
        }
    } else if (statsWindow_ > 0) { // 固定滑动窗：O(1)（engine/StatisticsEngine）
        StatsSnapshot sn;
        if (statEngine_.snapshot(sn)) {
            mMin_ = sn.min; mMax_ = sn.max; mMean_ = sn.mean; mRms_ = sn.rms;
            mVrms_ = sn.vrms; mIrms_ = sn.irms; mP_ = sn.p;
            mS_ = sn.s; mPF_ = sn.pf; mN_ = sn.n;
        }
    } else { // 可见窗口：全量扫描
        double t0 = 0, t1 = 0;
        timeRange(t0, t1);
        double mn = qInf(), mx = -qInf(), s = 0, ss = 0, sv = 0, ssv = 0, si = 0, ssi = 0, sp = 0;
        qint64 n = 0;
        int iv = 0, ii = 0;
        for (const QPointF& p : main) {
            if (p.x() < t0 || !std::isfinite(p.y())) continue;
            if (p.x() > t1) break;
            while (iv < vs.size() && vs[iv].x() < p.x()) ++iv;
            while (ii < is.size() && is[ii].x() < p.x()) ++ii;
            const double v = (vRef_ >= 0 && iv < vs.size() && std::abs(vs[iv].x()-p.x())<1e-9 && std::isfinite(vs[iv].y())) ? vs[iv].y() : 0;
            const double i = (iRef_ >= 0 && ii < is.size() && std::abs(is[ii].x()-p.x())<1e-9 && std::isfinite(is[ii].y())) ? is[ii].y() : 0;
            mn = std::min(mn, p.y()); mx = std::max(mx, p.y());
            s += p.y(); ss += p.y() * p.y();
            sv += v; ssv += v * v; si += i; ssi += i * i; sp += v * i;
            ++n;
        }
        if (n > 0) {
            mMin_ = mn; mMax_ = mx; mMean_ = s / n; mRms_ = std::sqrt(ss / n); mN_ = n;
            mVrms_ = std::sqrt(ssv / n); mIrms_ = std::sqrt(ssi / n); mP_ = sp / n;
            mS_ = mVrms_ * mIrms_; mPF_ = mS_ > 1e-12 ? mP_ / mS_ : 0;
        }
    }
    mVpp_ = mMax_ - mMin_;
    statsDirty_ = false;
}

double WaveformView::retentionSeconds() const {
    // 总点数预算：多路/高采样率时自动缩短回看深度，单路低速率保持60秒
    const double limit = lastRate_ > 0 ? kTotalPointsBudget / (lastRate_ * std::max(1, activeCount_)) : kRetentionSeconds;
    return std::max(0.5, std::min(kRetentionSeconds, limit));
}

void WaveformView::appendBlock(quint64 firstIndex, double rate, const QVector<double>& interleaved) {
    if (!std::isfinite(rate) || rate <= 0 || interleaved.size() % kChannelCount != 0) return;
    currentBoundsDirty_=true;
    lastRate_ = rate;
    const int rows = int(interleaved.size()) / kChannelCount;
    if (rows <= 0) return;
    const size_t vCol = vRef_ >= 0 ? size_t(vRef_) : 0;
    const double x0 = double(firstIndex) / rate, dx = 1.0 / rate;
    const double lastT = x0 + (rows - 1) * dx;
    const bool feedStats = statsWindow_ > 0 && !cursorsVisible_ && activeCount_ > 0;
    for (int ch = 0; ch < 32; ++ch) // 全部通道记录最新原始值（校准页辅助读数，与是否显示无关）
        lastRaw_[ch] = interleaved.at(size_t(rows - 1) * kChannelCount + size_t(ch));
    for (int ch = 0; ch < 32; ++ch) { // 各使能通道提取（每通道线性校准 y=k·x+b）
        if (!enabled_[ch]) continue;
        RingBuffer<QPointF>& s = series_[ch];
                double vmin = 1e300, vmax = -1e300; // 块内极值喂报警（捕获毛刺）
        for (int row = 0; row < rows; ++row) {
            const double t = x0 + row * dx;
            const double y = calibratedValue(ch,interleaved.at(size_t(row) * kChannelCount + size_t(ch)));
            s.append(QPointF(t, y));
            if (y < vmin) vmin = y;
            if (y > vmax) vmax = y;
        }
        if (std::isfinite(vmin) && std::isfinite(vmax)) alarm_.checkRange(ch, vmin, vmax);
    }
    if (feedStats) { // 主通道+基准进统计引擎（同步采样同点，v·i逐点乘有意义）
        const size_t mCol = size_t(mainChannel_);
        for (int row = 0; row < rows; ++row) {
            const double t = x0 + row * dx;
            const double mainRaw = interleaved.at(size_t(row) * kChannelCount + mCol);
            const double y = calibratedValue(mainChannel_,mainRaw);
            const double v = vRef_ >= 0 ? calibratedValue(vRef_,interleaved.at(size_t(row) * kChannelCount + vCol)) : 0;
            const double rawI = iRef_ >= 0 ? interleaved.at(size_t(row) * kChannelCount + size_t(iRef_)) : 0;
            const double i = iRef_ >= 0 ? calibratedValue(iRef_,rawI) : 0;
            if (std::isfinite(y)) statEngine_.push(t, y, std::isfinite(v)?v:0, std::isfinite(i)?i:0);
        }
        statEngine_.evictBefore(lastT - statsWindow_);
        recomputeStats(); // frozen display reads its snapshot; background trend uses live statistics.
        StatsSnapshot live;
        statEngine_.snapshot(live);
        trend_.onSample(lastT, statsWindow_,                                   // 趋势按统计窗节拍采样
                        live.mean,
                        live.rms,
                        live.vpp);
    } else {
        statsDirty_ = true;
    }
    const double retention = retentionSeconds();
    for (int ch = 0; ch < 32; ++ch) { // 各通道滚动裁剪
        RingBuffer<QPointF>& s = series_[ch];
        if (s.isEmpty()) continue;
        const double cut = s.last().x() - retention;
        int drop = 0;
        while (drop < s.size() && s.at(drop).x() < cut) ++drop;
        if (drop > 0) s.dropFront(drop);
    }
    // 软件触发检测：主通道过阈（用块前后的连续性，从上一块末值起判边沿）
    if (triggerArmed_) {
        const RingBuffer<QPointF>& m = series_[mainChannel_];
        if (m.size() >= 2) {
            const int from = qMax(0, m.size() - rows);
            double vPrev = m[qMax(0, from - 1)].y();
            for (int i = from; i < m.size(); ++i) {
                const double v = m[i].y();
                const bool hit = trigEdge_ == 0 ? (vPrev < trigLevel_ && v >= trigLevel_)
                                                : (vPrev > trigLevel_ && v <= trigLevel_);
                if (!hit) vPrev = v;
                if (hit) {
                    const double trigT = m[i].x();
                    const double span = qMax(1e-3, windowSeconds_);
                    viewT0_ = trigT - span * trigPre_ / 100.0;
                    viewT1_ = viewT0_ + span;
                    if (viewT0_ < 0) { viewT0_ = 0; viewT1_ = span; }
                    follow_ = false;
                    triggerArmed_ = trigAuto_; // Auto模式：命中后自动重新武装（下一次过阈再次定格）
                    if (frozen_) { freezeT0_=viewT0_; freezeT1_=viewT1_; for(int ch=0; ch<32; ++ch) frozenSeries_[ch]=series_[ch]; frozenTrend_=trend_; }
                    statsDirty_=true; specTimer_.invalidate(); currentBoundsDirty_=true; update();
                    emit triggerArmedChanged();
                    emit triggerFired(tr("已触发：t=%1  %2 %3V")
                        .arg(axisTimeText(trigT), trigEdge_ == 0 ? tr("↑上升沿") : tr("↓下降沿"))
                        .arg(trigLevel_, 0, 'f', 3));
                    break;
                }
            }
        }
    }
    if (!dragging_ && !frozen_) update();
}

void WaveformView::resetTrend() { trend_.reset(); }

// ===== 几何与坐标 =====

bool WaveformView::anyCurrentAxis() const {
    for (int ch = 16; ch < kChannelCount; ++ch) if (enabled_[ch]) return true;
    return false;
}

QRectF WaveformView::plotRect() const {
    const QRectF area = boundingRect();
    const double marginL = 52, marginR = anyCurrentAxis() ? 52 : 12, marginT = 20, marginB = 46;
    return QRectF(area.left() + marginL, area.top() + marginT,
                  area.width() - marginL - marginR, area.height() - marginT - marginB);
}

void WaveformView::timeRange(double& t0, double& t1) const {
    if (frozen_) {
        t0 = freezeT0_;
        t1 = freezeT1_;
    } else if (follow_) {
        t1 = series_[mainChannel_].isEmpty() ? windowSeconds_ : std::max(windowSeconds_, series_[mainChannel_].last().x());
        t0 = std::max(0.0, t1 - windowSeconds_);
    } else {
        t0 = viewT0_;
        t1 = viewT1_;
    }
}

void WaveformView::valueRangeV(double& y0, double& y1) const {
    if (yAuto_) { y1 = range_ * 1.05; y0 = -y1; }
    else { y0 = yLoV_; y1 = yHiV_; }
}

double WaveformView::currentDisplayFactor() const {
    double lo,hi; valueRangeA(lo,hi);
    return std::max(std::abs(lo),std::abs(hi))<1.0 ? 1000.0 : 1.0;
}
QString WaveformView::currentDisplayUnit() const { return currentDisplayFactor()>1 ? QStringLiteral("mA") : QStringLiteral("A"); }

void WaveformView::valueRangeA(double& y0, double& y1) const {
    if (yAuto_) {
        y0 = qInf(); y1 = -qInf();
        for (int ch = 16; ch < kChannelCount; ++ch) {
            if (!enabled_[ch]) continue;
            const double half = range_ * std::abs(cal_.k(ch)) * 1.05;
            y0 = std::min(y0, cal_.b(ch) - half);
            y1 = std::max(y1, cal_.b(ch) + half);
        }
        if (!std::isfinite(y0) || !std::isfinite(y1)) { y0 = -range_ * 1.05; y1 = range_ * 1.05; }
        if(currentBoundsDirty_) {
            double observedLow=qInf(),observedHigh=-qInf();
        for(int ch=16;ch<kChannelCount;++ch) {
            if(!enabled_[ch]) continue;
            const auto& series=displaySeries(ch);
            for(const auto& point:series) if(std::isfinite(point.y())) {
                observedLow=std::min(observedLow,point.y());observedHigh=std::max(observedHigh,point.y());
            }
        }
            currentBoundsLow_=observedLow;currentBoundsHigh_=observedHigh;currentBoundsDirty_=false;
        }
        const double observedLow=currentBoundsLow_, observedHigh=currentBoundsHigh_;
        if(std::isfinite(observedLow) && std::isfinite(observedHigh) && std::max(std::abs(observedLow),std::abs(observedHigh))<1.0) {
            const double margin=std::max((observedHigh-observedLow)*0.1,1e-6);
            y0=observedLow-margin;y1=observedHigh+margin;
        }
    } else { y0 = yLoA_; y1 = yHiA_; }
}

double WaveformView::timeAt(double x) const {
    double t0 = 0, t1 = 0;
    timeRange(t0, t1);
    const QRectF plot = plotRect();
    return t0 + (x - plot.left()) / std::max(1.0, plot.width()) * (t1 - t0);
}

double WaveformView::valueAtV(double y) const {
    double y0 = 0, y1 = 0;
    valueRangeV(y0, y1);
    const QRectF plot = plotRect();
    return y1 - (y - plot.top()) / std::max(1.0,plot.height()) * (y1 - y0);
}

double WaveformView::valueAtA(double y) const {
    double y0 = 0, y1 = 0;
    valueRangeA(y0, y1);
    const QRectF plot = plotRect();
    return y1 - (y - plot.top()) / std::max(1.0,plot.height()) * (y1 - y0);
}

void WaveformView::zoomTime(double anchorTime, double factor) {
    double t0 = 0, t1 = 0;
    timeRange(t0, t1);
    if (!std::isfinite(anchorTime) || !std::isfinite(factor) || factor<=0 || t1<=t0) return;
    anchorTime=qBound(t0,anchorTime,t1);
    factor=qBound(1e-4,(t1-t0)*factor,3600.0)/(t1-t0);
    if (frozen_) { // 示波器Stop规范：冻结期间缩放=查看历史，窗口演进但不退出Stop
        const double left = anchorTime - freezeT0_, right = freezeT1_ - anchorTime;
        freezeT0_ = anchorTime - left * factor;
        freezeT1_ = anchorTime + right * factor;
        if (freezeT1_ - freezeT0_ < 1e-4) freezeT1_ = freezeT0_ + 1e-4;
    } else {
        if (follow_) { viewT0_ = t0; viewT1_ = t1; }
        const double left = anchorTime - viewT0_, right = viewT1_ - anchorTime;
        viewT0_ = anchorTime - left * factor;
        viewT1_ = anchorTime + right * factor;
        if (viewT1_ - viewT0_ < 1e-4) viewT1_ = viewT0_ + 1e-4;
        follow_ = false;
    }
    statsDirty_ = true;
    specTimer_.invalidate(); currentBoundsDirty_=true;
    update();
}

void WaveformView::zoomValueBoth(double anchorV, double anchorA, double factor) {
    double v0 = 0, v1 = 0, a0 = 0, a1 = 0;
    valueRangeV(v0, v1);
    valueRangeA(a0, a1);
    if (!std::isfinite(anchorV) || !std::isfinite(anchorA) || !std::isfinite(factor) || factor<=0) return;
    anchorV=qBound(v0,anchorV,v1); anchorA=qBound(a0,anchorA,a1);
    factor=std::max(factor,std::max(1e-6/(v1-v0),1e-9/(a1-a0)));
    factor=std::min(factor,std::min(1e12/(v1-v0),1e15/(a1-a0)));
    if (yAuto_) { yLoV_ = v0; yHiV_ = v1; yLoA_ = a0; yHiA_ = a1; }
    const double lv = anchorV - yLoV_, rv = yHiV_ - anchorV;
    yLoV_ = anchorV - lv * factor;
    yHiV_ = anchorV + rv * factor;
    const double la = anchorA - yLoA_, ra = yHiA_ - anchorA;
    yLoA_ = anchorA - la * factor;
    yHiA_ = anchorA + ra * factor;
    if (yHiV_ - yLoV_ < 1e-6) yHiV_ = yLoV_ + 1e-6;
    if (yHiA_ - yLoA_ < 1e-9) yHiA_ = yLoA_ + 1e-9;
    yAuto_ = false;
    update();
}

// ===== 交互 =====

int WaveformView::cursorNear(double x) const {
    if (!cursorsVisible_ || spectrumMode_ || trendMode_) return -1;
    if (std::abs(x - cursorX(0)) < 8) return 0;
    if (std::abs(x - cursorX(1)) < 8) return 1;
    return -1;
}

double WaveformView::cursorX(int index) const {
    const QRectF plot = plotRect();
    return plot.left() + (index == 0 ? cursorA_ : cursorB_) * plot.width();
}

void WaveformView::wheelEvent(QWheelEvent* event) {
    const QPointF position = event->position();
    if (!plotRect().contains(position) || spectrumMode_ || (event->angleDelta().y()==0 && event->pixelDelta().y()==0)) { event->ignore(); return; }
    const double factor = (event->angleDelta().y() != 0 ? event->angleDelta().y() : event->pixelDelta().y()) > 0 ? 1.0 / kZoomStep : kZoomStep;
    if (event->modifiers() & Qt::ControlModifier)
        zoomValueBoth(valueAtV(position.y()), valueAtA(position.y()), factor);
    else
        zoomTime(timeAt(position.x()), factor);
    event->accept();
}

void WaveformView::mousePressEvent(QMouseEvent* event) {
    const QPointF position = event->position();
    if (event->button() == Qt::LeftButton) { // 图例命中：仅切换曲线显示，保留采集、统计与历史数据
        for (int i = 0; i < legendRects_.size(); ++i)
            if (legendRects_.at(i).contains(position)) {
                const int channel = legendChannels_.at(i);
                hidden_[channel] = !hidden_[channel];
                specTimer_.invalidate(); currentBoundsDirty_=true;
                update();
                event->accept();
                return;
            }
    }
    if (event->button() == Qt::RightButton) {
        resetView();
        event->accept();
        return;
    }
    if (event->button() != Qt::LeftButton || !plotRect().contains(position) || spectrumMode_) { event->ignore(); return; }
    draggingCursor_ = cursorNear(position.x());
    dragging_ = draggingCursor_ < 0;
    lastPos_ = position;
    timeRange(pressT0_,pressT1_);
    if (dragging_) setCursor(QCursor(Qt::ClosedHandCursor));
    event->accept();
}

void WaveformView::mouseMoveEvent(QMouseEvent* event) {
    const QPointF position = event->position();
    if (draggingCursor_ >= 0) {
        const QRectF plot = plotRect();
        const double fraction = qBound(0.0, (position.x() - plot.left()) / plot.width(), 1.0);
        if (draggingCursor_ == 0) cursorA_ = fraction; else cursorB_ = fraction;
        statsDirty_ = true;
        specTimer_.invalidate(); currentBoundsDirty_=true;
        update();
        event->accept();
        return;
    }
    if (!dragging_) return;
    if (follow_ && !frozen_) { viewT0_=pressT0_; viewT1_=pressT1_; follow_=false; }
    const QPointF delta = position - lastPos_;
    lastPos_ = position;
    const QRectF plot = plotRect();
    double t0 = 0, t1 = 0, v0 = 0, v1 = 0, a0 = 0, a1 = 0;
    timeRange(t0, t1);
    valueRangeV(v0, v1);
    valueRangeA(a0, a1);
    const double dt = -delta.x() / plot.width() * (t1 - t0);
    if (frozen_) { // 示波器Stop规范：平移查看历史不退出Stop（❄保留）
        freezeT0_ += dt;
        freezeT1_ += dt;
    } else {
        if (follow_) { viewT0_ = t0; viewT1_ = t1; }
        viewT0_ += dt;
        viewT1_ += dt;
        follow_ = false;
    }
    if (!yAuto_) { // 双侧Y同步平移
        const double dv = delta.y() / plot.height() * (v1 - v0);
        const double da = delta.y() / plot.height() * (a1 - a0);
        yLoV_ += dv; yHiV_ += dv;
        yLoA_ += da; yHiA_ += da;
    }
    statsDirty_ = true;
    specTimer_.invalidate(); currentBoundsDirty_=true;
    update();
    event->accept();
}

void WaveformView::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return;
    draggingCursor_ = -1;
    dragging_ = false;
    setCursor(QCursor(Qt::CrossCursor));
    update();
    event->accept();
}

void WaveformView::mouseDoubleClickEvent(QMouseEvent* event) {
    if (plotRect().contains(event->position())) resetView();
    event->accept();
}

void WaveformView::hoverMoveEvent(QHoverEvent* event) {
    hoverPos_ = event->position();
    hovering_ = plotRect().contains(hoverPos_);
    update();
    event->accept();
}

void WaveformView::hoverLeaveEvent(QHoverEvent* event) {
    hovering_ = false;
    update();
    event->accept();
}

void WaveformView::mouseUngrabEvent() {
    draggingCursor_=-1;
    dragging_=false;
    setCursor(QCursor(Qt::CrossCursor));
    update();
}

// ===== 工具栏操作 =====

void WaveformView::resetView() {
    follow_ = true;
    yAuto_ = true;
    if (frozen_) setFrozen(false);
    specTimer_.invalidate(); currentBoundsDirty_=true;
    mouseUngrabEvent();
    statsDirty_ = true;
    update();
}

void WaveformView::zoomIn() {
    const double anchor = hovering_ ? timeAt(hoverPos_.x()) : timeAt(plotRect().center().x());
    zoomTime(anchor, 1.0 / kZoomStep);
}

void WaveformView::zoomOut() {
    const double anchor = hovering_ ? timeAt(hoverPos_.x()) : timeAt(plotRect().center().x());
    zoomTime(anchor, kZoomStep);
}

void WaveformView::autoScaleY() {
    double t0 = 0, t1 = 0;
    timeRange(t0, t1);
    double mnV = qInf(), mxV = -qInf();
    bool found = false;
    for (int ch = 0; ch < 16; ++ch) { // V侧：全部已选电压通道
        if (!enabled_[ch]) continue;
        for (const QPointF& p : displaySeries(ch)) {
            if (p.x() < t0 || p.x() > t1) continue;
            mnV = std::min(mnV, p.y());
            mxV = std::max(mxV, p.y());
        }
    }
    if (std::isfinite(mnV) && std::isfinite(mxV)) {
        found = true;
        const double margin = std::max((mxV - mnV) * 0.1, 1e-3);
        yLoV_ = mnV - margin;
        yHiV_ = mxV + margin;
    }
    if (anyCurrentAxis()) { // A侧：全部已选电流通道
        double mnA = qInf(), mxA = -qInf();
        for (int ch = 16; ch < kChannelCount; ++ch) {
            if (!enabled_[ch]) continue;
            for (const QPointF& p : displaySeries(ch)) {
                if (p.x() < t0 || p.x() > t1 || !std::isfinite(p.y())) continue;
                mnA = std::min(mnA, p.y());
                mxA = std::max(mxA, p.y());
            }
        }
        if (std::isfinite(mnA) && std::isfinite(mxA)) {
            found = true;
        const double margin = std::max((mxA - mnA) * 0.1, 1e-6);
            yLoA_ = mnA - margin;
            yHiA_ = mxA + margin;
        }
    }
    if (found) yAuto_ = false;
    update();
}

// ===== 导出 =====

bool WaveformView::exportCsv(const QUrl& fileUrl) {
    QVector<int> channels;
    QVector<QVector<QPointF>> series;
    for (int ch = 0; ch < 32; ++ch)
        if (enabled_[ch]) { channels.append(ch); series.append(displaySeries(ch).toVector()); }
    double t0 = 0, t1 = 0;
    timeRange(t0, t1);
    return CsvExporter::writeCsvFile(fileUrl.toLocalFile(), t0, t1, channels, series, iRef_, lastRate_);
}

void WaveformView::exportCsvAsync(const QUrl& fileUrl) {
    // 主线程取快照（QVector 隐式共享，拷贝 O(1)），工作线程只读写文件与快照——与采集追加并发安全（COW）
    QVector<int> channels;
    QVector<QVector<QPointF>> series;
    for (int ch = 0; ch < 32; ++ch)
        if (enabled_[ch]) { channels.append(ch); series.append(displaySeries(ch).toVector()); }
    double t0 = 0, t1 = 0;
    timeRange(t0, t1);
    const int iRef = iRef_;
    const double rate = lastRate_;
    const QString path = fileUrl.toLocalFile();
    pendingExports_.addFuture(QtConcurrent::run([this, path, t0, t1, channels, series, iRef, rate]() {
        const bool ok = CsvExporter::writeCsvFile(path, t0, t1, channels, series, iRef, rate);
        QMetaObject::invokeMethod(this, [this, ok, path] { emit exportFinished(ok, path); }, Qt::QueuedConnection);
    }));
}

// ===== 绘制 =====

void WaveformView::drawLegend(QPainter* painter, const QRectF& plot) {
    legendRects_.clear();
    legendChannels_.clear();
    const QFontMetricsF metrics(painter->font());
    double x = plot.left() + 8;
    const double y = plot.top() - 6;
    for (int ch = 0; ch < 32; ++ch) {
        if (!enabled_[ch]) continue;
        const QColor color = hidden_[ch] ? kTextColor.darker(200) : channelColor(ch);
        const QString tag = ch == iRef_ ? QStringLiteral("·A") : (ch == vRef_ ? QStringLiteral("·V") : QString());
        const QString text = channelName(ch) + tag + (ch == mainChannel_ ? QStringLiteral("◆") : QString());
        const double width = 16 + metrics.horizontalAdvance(text) + 10;
        if (x + width > plot.right()) break; // 放不下省略（8路一般放得下）
        painter->setPen(QPen(color, 3));
        painter->drawLine(QPointF(x, y), QPointF(x + 12, y));
        painter->setPen(hidden_[ch] || ch == mainChannel_ ? color : kTextColor);
        painter->drawText(QPointF(x + 16, y + 4), text);
        legendRects_.append(QRectF(x - 2, y - 10, width + 2, 20));
        legendChannels_.append(ch);
        x += width + 4;
    }
    if (frozen_) { // 冻结提示接在图例后
        painter->setPen(kTextColor);
        painter->drawText(QPointF(x + 6, y + 4), tr("❄已冻结"));
    } else if (!follow_) {
        painter->setPen(kTextColor);
        painter->drawText(QPointF(x + 6, y + 4), tr("⏸已暂停跟随"));
    }
}

void WaveformView::drawAxes(QPainter* painter, const QRectF& plot, double t0, double t1) {
    const QRectF area = boundingRect();
    QFont font = painter->font();
    font.setPointSizeF(8);
    painter->setFont(font);
    QPen grid(kGridColor, 1);
    painter->setPen(grid);
    double v0 = 0, v1 = 0, a0 = 0, a1 = 0;
    valueRangeV(v0, v1);
    valueRangeA(a0, a1);
    const double spanV = v1 - v0, spanA = a1 - a0;
    const double spanT = t1 - t0;
    const int vDec = spanV >= 20 ? 0 : spanV >= 2 ? 1 : spanV >= 0.2 ? 2 : 3;
    const double aFactor=currentDisplayFactor(), displaySpanA=spanA*aFactor;
    const int aDec = displaySpanA >= 20 ? 0 : displaySpanA >= 2 ? 1 : displaySpanA >= 0.2 ? 2 : 3;
    for (int i = 0; i <= 10; ++i) {
        const double y = plot.top() + plot.height() * i / 10;
        painter->drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        painter->setPen(kTextColor);
        painter->drawText(QRectF(area.left(), y - 7, 46, 14), Qt::AlignRight | Qt::AlignVCenter,
                          QString::number(v1 - spanV * i / 10, 'f', vDec)); // 左轴V
        if (anyCurrentAxis())
            painter->drawText(QRectF(plot.right() + 6, y - 7, 46, 14), Qt::AlignLeft | Qt::AlignVCenter,
                              QString::number((a1 - spanA * i / 10)*aFactor, 'f', aDec)); // 右轴A
        painter->setPen(grid);
    }
    // X轴：1-2-5 步长 + 整数吸附（行业记录仪规范），竖向网格线与刻度对齐。
    // 三种基准共用本逻辑：绝对墙钟（吸附墙钟整秒/整毫秒）、相对T+（吸附T+整值）、
    // 样本点数（在点数域吸附——标签即整万/整十万级点数，与CSV Index同口径）。
    if (spanT > 0) {
        const int maxTicks = qMax(3, int(plot.width() / 88.0)); // 标签最小间距≈88px（hh:mm:ss.zzz）
        const auto niceStep = [](double raw) {
            const double mag = qPow(10.0, qFloor(std::log10(raw)));
            const double norm = raw / mag;
            return (norm <= 1.0 ? 1.0 : norm <= 2.0 ? 2.0 : norm <= 5.0 ? 5.0 : 10.0) * mag;
        };
        const bool pts = (timeBase_ == TimeSamples && lastRate_ > 0); // 点数模式（尚无数据时退化为秒域）
        const double toUnit = pts ? lastRate_ : 1.0;                   // 秒 → 刻度单位（点数或秒）
        const double u0 = t0 * toUnit, u1 = t1 * toUnit;
        const double step = niceStep((u1 - u0) / maxTicks);
        // 吸附基准：绝对模式平移到墙钟整值（内部t是相对秒）；相对/点数模式以采集启动为原点
        const double snapShift = (!pts && timeBase_ == TimeAbsolute && startEpochMs_ > 0)
                                     ? startEpochMs_ / 1000.0 * toUnit : 0.0;
        const qint64 kFirst = qint64(std::ceil((u0 + snapShift) / step - 1e-9));
        const qint64 kLast = qint64(std::floor((u1 + snapShift) / step + 1e-9));
        const int digits = qBound(0, qCeil(-std::log10(step + 1e-12)), 6); // 精度随步长自适应（≥1无小数→µs级6位）
        for (qint64 k = kFirst; k <= kLast; ++k) {
            const double t = (k * step - snapShift) / toUnit; // 相对域时间（秒）
            const double x = plot.left() + (t - t0) / spanT * plot.width();
            if (x < plot.left() - 0.5 || x > plot.right() + 0.5) continue;
            painter->drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
            painter->setPen(kTextColor);
            painter->drawText(QRectF(x - 44, plot.bottom() + 3, 88, 14), Qt::AlignHCenter | Qt::AlignVCenter,
                              tickLabel(t, step / toUnit, digits));
            painter->setPen(grid);
        }
    }
    QPen center(kGridColor.lighter(140), 1, Qt::DotLine);
    painter->setPen(center);
    painter->drawLine(QPointF(plot.left(), plot.center().y()), QPointF(plot.right(), plot.center().y()));
    painter->drawLine(QPointF(plot.center().x(), plot.top()), QPointF(plot.center().x(), plot.bottom()));
    painter->setPen(kAxisColor);
    painter->drawRect(plot);
    if (anyCurrentAxis()) { // 轴单位标注
        painter->setPen(kTextColor);
        painter->drawText(QRectF(area.left(), plot.top() - 16, 46, 12), Qt::AlignRight, QStringLiteral("(V)"));
        painter->drawText(QRectF(plot.right() + 6, plot.top() - 16, 46, 12), Qt::AlignLeft, QStringLiteral("(%1)").arg(currentDisplayUnit()));
    }
    if (timeBase_ == TimeSamples && lastRate_ > 0) // 点数模式：X轴单位标注
        painter->drawText(QRectF(plot.right() - 60, plot.bottom() + 3, 56, 14), Qt::AlignRight | Qt::AlignVCenter,
                          tr("(点)"));
    painter->setPen(QColor(0x6f, 0x8a, 0x76));
    painter->drawText(QRectF(plot.left(), plot.bottom() + 18, plot.width(), 14), Qt::AlignHCenter | Qt::AlignVCenter,
                      tr("Vpp=峰峰值(Max−Min)｜Max/Min=最大/最小值｜Mean=平均值(直流分量)｜RMS=有效值(均方根)｜N=统计点数"));
}

void WaveformView::drawCursors(QPainter* painter, const QRectF& plot, double t0, double t1) {
    const double xa = cursorX(0), xb = cursorX(1);
    const double ta = t0 + (xa - plot.left()) / plot.width() * (t1 - t0);
    const double tb = t0 + (xb - plot.left()) / plot.width() * (t1 - t0);
    const auto sampleAt = [&](int ch, double t) -> double {
        const RingBuffer<QPointF>& s = displaySeries(ch);
        double best = qQNaN(), bestDist = qInf();
        for (const QPointF& p : s) {
            const double d = std::abs(p.x() - t);
            if (d < bestDist) { bestDist = d; best = p.y(); }
        }
        return best;
    };
    const double cursorFactor=mainChannel_>=16 ? currentDisplayFactor() : 1.0;
    const double va = sampleAt(mainChannel_, ta)*cursorFactor, vb = sampleAt(mainChannel_, tb)*cursorFactor;
    QPen pen(kCursorColor, 1, Qt::DashLine);
    painter->setPen(pen);
    painter->drawLine(QPointF(xa, plot.top()), QPointF(xa, plot.bottom()));
    painter->drawLine(QPointF(xb, plot.top()), QPointF(xb, plot.bottom()));
    painter->drawText(QRectF(xa - 20, plot.top() + 2, 40, 14), Qt::AlignHCenter, QStringLiteral("A"));
    painter->drawText(QRectF(xb - 20, plot.top() + 2, 40, 14), Qt::AlignHCenter, QStringLiteral("B"));
    char text[192];
    std::snprintf(text, sizeof text,
                  "A %s  %s\nB %s  %s\ndt=%.6fs  f=%.2fHz  d%s=%s",
                  axisTimeText(ta).toUtf8().constData(), std::isnan(va) ? "--" : QString::number(va, 'f', 3).toUtf8().constData(),
                  axisTimeText(tb).toUtf8().constData(), std::isnan(vb) ? "--" : QString::number(vb, 'f', 3).toUtf8().constData(),
                  std::abs(tb - ta), std::abs(tb - ta) > 1e-9 ? 1.0 / std::abs(tb - ta) : 0.0,
                  mainChannel_ >= 16 ? "I" : "V",
                  (std::isnan(va) || std::isnan(vb)) ? "--" : QString::number(vb - va, 'f', 3).toUtf8().constData());
    const QFontMetricsF metrics(painter->font());
    const QStringList lines = QString::fromUtf8(text).split(QLatin1Char('\n'));
    double width = 0;
    for (const QString& line : lines) width = std::max(width, metrics.horizontalAdvance(line));
    const QRectF box(plot.right() - width - 14, plot.top() + 4, width + 10, metrics.height() * lines.size() + 6);
    painter->fillRect(box, QColor(0x14, 0x1c, 0x12, 0xd8));
    painter->setPen(kCursorColor);
    painter->drawText(box.adjusted(5, 3, -5, -3), Qt::AlignLeft | Qt::AlignTop, QString::fromUtf8(text));
}

void WaveformView::drawMeasurements(QPainter* painter, const QRectF& plot) {
    if (statsDirty_) recomputeStats();
    if (mN_ <= 0) return;
    const QString windowText = cursorsVisible_ ? tr("W=游标区间")
        : statsWindow_ > 0 ? QStringLiteral("W=%1s").arg(statsWindow_)
        : tr("W=可见窗口");
    const double factor=mainChannel_>=16 ? currentDisplayFactor() : 1.0;
    const QString mainTag = channelName(mainChannel_)
        + (mainChannel_ >= 16 ? QStringLiteral("·")+currentDisplayUnit() : QStringLiteral("·V"));
    char text[256];
        std::snprintf(text, sizeof text, "%s %s  Vpp=%.3f  Max=%.3f  Min=%.3f\nMean=%.3f  RMS=%.3f  N=%lld",
                      windowText.toUtf8().constData(), mainTag.toUtf8().constData(), mVpp_*factor, mMax_*factor, mMin_*factor, mMean_*factor, mRms_*factor, mN_);
    const QFontMetricsF metrics(painter->font());
    const QStringList lines = QString::fromUtf8(text).split(QLatin1Char('\n'));
    double width = 0;
    for (const QString& line : lines) width = std::max(width, metrics.horizontalAdvance(line));
    const double top = plot.top() + (cursorsVisible_ ? 4 + metrics.height() * 3 + 12 : 4);
    const QRectF box(plot.right() - width - 14, top, width + 10, metrics.height() * lines.size() + 6);
    painter->fillRect(box, QColor(0x10, 0x18, 0x12, 0xc8));
    painter->setPen(kTextColor);
    painter->drawText(box.adjusted(5, 3, -5, -3), Qt::AlignLeft | Qt::AlignTop, QString::fromUtf8(text));
}

void WaveformView::drawTrend(QPainter* painter, const QRectF& plot, double t0, double t1) {
    const TrendStore& shown = frozen_ ? frozenTrend_ : trend_;
    double mn = qInf(), mx = -qInf();
    for (int k = 0; k < 3; ++k) {
        const QVector<QPointF>& s = shown.series(k);
        for (const QPointF& p : s) {
            if (p.x() < t0 || p.x() > t1) continue;
            mn = std::min(mn, p.y());
            mx = std::max(mx, p.y());
        }
    }
    if (!std::isfinite(mn) || !std::isfinite(mx)) {
        painter->setPen(kTextColor);
        painter->drawText(plot, Qt::AlignCenter, tr("无趋势数据（采集并将统计窗设为 0.2s/1s/5s 后生成）"));
        return;
    }
    const double margin = std::max((mx - mn) * 0.15, 1e-3);
    const double yLo = mn - margin, yHi = mx + margin;
    const auto mapX = [&](double t) { return plot.left() + (t - t0) / (t1 - t0) * plot.width(); };
    const auto mapY = [&](double v) { return plot.bottom() - (v - yLo) / (yHi - yLo) * plot.height(); };
    painter->save();
    painter->setClipRect(plot);
    const auto drawSeries = [&](const QVector<QPointF>& s, const QColor& color, Qt::PenStyle style) {
        painter->setPen(QPen(color, 1, style));
        for (int i = 1; i < s.size(); ++i) {
            const QPointF& a = s[i - 1];
            const QPointF& b = s[i];
            if (b.x() < t0 || a.x() > t1) continue;
            painter->drawLine(mapX(a.x()), mapY(a.y()), mapX(b.x()), mapY(b.y()));
        }
    };
    drawSeries(shown.series(0), kPalette[0], Qt::SolidLine);
    drawSeries(shown.series(1), kRmsColor, Qt::DashLine);
    drawSeries(shown.series(2), kVppColor, Qt::DashLine);
    painter->restore();
    const QString l1 = QStringLiteral("Mean");
    const QString l2 = QStringLiteral("RMS");
    const QString l3 = QStringLiteral("Vpp");
    char text[128];
    std::snprintf(text, sizeof text, "%.3f  %.3f  %.3f",
                  shown.last(0), shown.last(1), shown.last(2));
    double x = plot.left() + 8;
    const double y = plot.top() - 6;
    const QFontMetricsF metrics(painter->font());
    const auto key = [&](const QColor& c, Qt::PenStyle st, const QString& label) {
        painter->setPen(QPen(c, 2, st));
        painter->drawLine(QPointF(x, y), QPointF(x + 14, y));
        painter->setPen(kTextColor);
        painter->drawText(QPointF(x + 18, y + 4), label);
        x += 18 + metrics.horizontalAdvance(label) + 12;
    };
    key(kPalette[0], Qt::SolidLine, l1);
    key(kRmsColor, Qt::DashLine, l2);
    key(kVppColor, Qt::DashLine, l3);
    painter->setPen(kTextColor);
    painter->drawText(QPointF(x, y + 4), QString::fromUtf8(text));
}


// ===== FFT频谱视图：主通道当前统计窗口（游标区间/固定窗/可见窗口），Hanning窗，谐波柱+THD（IEC简化口径） =====

void WaveformView::fftRadix2(double* re, double* im, int n) {
    // 位反转
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); }
    }
    for (int len = 2; len <= n; len <<= 1) {
        const double ang = -2.0 * M_PI / len;
        const double wr = std::cos(ang), wi = std::sin(ang);
        for (int i = 0; i < n; i += len) {
            double cr = 1, ci = 0;
            for (int k = 0; k < len / 2; ++k) {
                const double ur = re[i + k], ui = im[i + k];
                const double vr = re[i + k + len / 2] * cr - im[i + k + len / 2] * ci;
                const double vi = re[i + k + len / 2] * ci + im[i + k + len / 2] * cr;
                re[i + k] = ur + vr; im[i + k] = ui + vi;
                re[i + k + len / 2] = ur - vr; im[i + k + len / 2] = ui - vi;
                const double ncr = cr * wr - ci * wi;
                ci = cr * wi + ci * wr;
                cr = ncr;
            }
        }
    }
}

void WaveformView::computeSpectrum() { computeSpectrum(mainChannel_); }

void WaveformView::computeSpectrum(int channel) {
    specMag_.clear();
    specHarm_.clear();
    specNIn_=specNfft_=specMaxH_=specK1_=0; specF0_=specVrms_=specThd_=0;
    const RingBuffer<QPointF>& s = displaySeries(channel);
    if (s.size() < 16 || lastRate_ <= 0) return;

    // 统计窗口口径与测量框一致：游标区间 > 固定滑动窗 > 可见窗口
    double tStart = 0, tEnd = 0;
    if (cursorsVisible_) {
        tStart = timeAt(cursorX(0)); tEnd = timeAt(cursorX(1));
        if (tStart > tEnd) std::swap(tStart, tEnd);
    } else if (statsWindow_ > 0) {
        tStart = s.last().x() - statsWindow_; tEnd = s.last().x();
    } else {
        timeRange(tStart, tEnd);
    }
    int iBegin = -1, iEnd = s.size();
    for (int i = 0; i < s.size(); ++i) { if (s[i].x() >= tStart) { iBegin = i; break; } }
    if (iBegin < 0) return;
    for (int i = iBegin; i < s.size(); ++i) { if (s[i].x() > tEnd) { iEnd = i; break; } }

    // Use the newest contiguous valid segment; gaps must not turn into zero-valued samples.
    while (iEnd>iBegin && !std::isfinite(s[iEnd-1].y())) --iEnd;
    for(int i=iEnd-1;i>=iBegin;--i) if(!std::isfinite(s[i].y())) { iBegin=i+1; break; }
    const int kMaxIn = 1 << 17;                       // 输入上限131072点（防可见窗口过大拖慢重算）
    const int count = iEnd - iBegin;
    if (count < 16) return;
    const int nIn = qMin(count, kMaxIn);              // 超限时取窗口内最新一段
    const int off = iEnd - nIn;
    int nFft = 1;                                     // 补零到2的幂（radix-2）
    while (nFft < nIn) nFft <<= 1;
    std::vector<double> re(nFft, 0.0), im(nFft, 0.0);
    double mean=0, windowSum=0;
    for(int i=0;i<nIn;++i) mean+=s[off+i].y();
    mean/=nIn;
    for (int i = 0; i < nIn; ++i) {
        const double phase=2.0*M_PI*i/(nIn-1);
        const double w = spectrumWindow_==0 ? 0.5*(1.0-std::cos(phase))
            : 0.21557895-0.41663158*std::cos(phase)+0.277263158*std::cos(2*phase)
              -0.083578947*std::cos(3*phase)+0.006947368*std::cos(4*phase);
        re[i] = (s[off + i].y()-mean) * w;
        windowSum+=w;
    }
    fftRadix2(re.data(), im.data(), nFft);

    const int half = nFft / 2;
    specMag_.assign(half, 0.0);                       // 单边幅值谱（V峰值）：补窗幅值恢复按实际点数nIn
    for (int k = 1; k < half; ++k) specMag_[k] = 2.0 * std::hypot(re[k], im[k]) / windowSum;
    specRate_ = lastRate_;
    specNIn_ = nIn; specNfft_ = nFft;
    specBinHz_ = specRate_ / nFft;

    specK1_ = 1;                                      // 基波=最大谱峰（跳过直流邻bin）
    for (int k = 2; k < half; ++k) if (specMag_[k] > specMag_[specK1_]) specK1_ = k;
    double offset=0, peak=specMag_[specK1_];
    if(specK1_>1 && specK1_+1<half && peak>1e-12) {
        const double left=std::log(std::max(1e-30,specMag_[specK1_-1]));
        const double center=std::log(peak), right=std::log(std::max(1e-30,specMag_[specK1_+1]));
        const double denominator=left-2*center+right;
        if(std::abs(denominator)>1e-12) {
            offset=qBound(-0.5,0.5*(left-right)/denominator,0.5);
            if(spectrumWindow_==0) peak=std::exp(center-0.25*(left-right)*offset);
        }
    }
    specF0_ = (specK1_+offset) * specBinHz_;
    specMaxH_ = qMin(50, int((half - 1) * specBinHz_ / qMax(specF0_, specBinHz_)));
    double sumH2 = 0;
    for (int m = 2; m <= specMaxH_; ++m) {
        const int k = qRound(specF0_/specBinHz_ * m);
        if (k >= half) break;
        sumH2 += specMag_[k] * specMag_[k];
    }
    specThd_ = specMag_[specK1_] > 1e-12 ? std::sqrt(sumH2) / peak * 100.0 : 0.0;
    specVrms_ = peak / M_SQRT2;
    // A Hann main lobe cannot resolve adjacent harmonics in a very short record.
    // Do not present leakage from a one-cycle window as measured distortion.
    if(specF0_*nIn/specRate_<(spectrumWindow_==1?10.0:5.0)) specThd_=qQNaN();
    for (int m = 2; m <= qMin(6, specMaxH_); ++m) {
        const int k = specK1_ * m;
        if (k >= half) break;
        specHarm_ += QStringLiteral("H%1=%2V ").arg(m).arg(specMag_[k] / M_SQRT2, 0, 'f', 3);
    }
}

void WaveformView::drawSpectrum(QPainter* painter, const QRectF& plot) {
    painter->fillRect(plot, kBgColor);
    QFont font=painter->font(); font.setPointSizeF(8); painter->setFont(font);
    painter->setPen(kTextColor);
    // Recompute all visible traces together; preserve the public main-channel FFT results.
    if (!specTimer_.isValid() || specTimer_.elapsed() >= 200) {
        spectrumTraces_.clear();
        for (int ch=0; ch<kChannelCount; ++ch) {
            if (!enabled_[ch] || hidden_[ch]) continue;
            computeSpectrum(ch);
            if (specMag_.empty()) continue;
            spectrumTraces_.push_back({ch,specNIn_,specNfft_,specBinHz_,specF0_,specVrms_,specThd_,specMag_});
        }
        computeSpectrum();
        specTimer_.restart();
    }
    if (spectrumTraces_.empty()) {
        painter->drawText(plot,Qt::AlignCenter,tr("频谱：已显示通道的统计窗口需至少16点；点击图例可恢复隐藏通道"));
        return;
    }
    double fShow=0, maxV=0, maxA=0;
    bool hasV=false, hasA=false;
    for (const auto& trace:spectrumTraces_) {
        fShow=std::max(fShow,std::min(8.0*trace.f0,lastRate_*0.45));
        hasA |= trace.channel>=16; hasV |= trace.channel<16;
    }
    if (!(fShow>0)) return;
    for (const auto& trace:spectrumTraces_) {
        double& maximum=trace.channel>=16 ? maxA : maxV;
        const int last=std::min(int(trace.magnitude.size())-1,int(fShow/trace.binHz));
        for(int k=1;k<=last;++k) maximum=std::max(maximum,trace.magnitude[k]);
    }
    maxV=maxV>1e-12 ? maxV*1.15 : 1; maxA=maxA>1e-12 ? maxA*1.15 : 1;
    const double spectrumCurrentFactor=maxA<1.0 ? 1000.0 : 1.0;
    const QString spectrumCurrentUnit=spectrumCurrentFactor>1 ? QStringLiteral("mA") : QStringLiteral("A");
    const auto fx=[&](double f){return plot.left()+f/fShow*plot.width();};
    for(int i=0;i<=8;++i) {
        const double f=fShow*i/8, x=fx(f);
        painter->setPen(QPen(kGridColor,1)); painter->drawLine(QPointF(x,plot.top()),QPointF(x,plot.bottom()));
        painter->setPen(kTextColor);
        painter->drawText(QRectF(x-34,plot.bottom()+3,68,14),Qt::AlignHCenter,
            f>=1000 ? QStringLiteral("%1k").arg(f/1000,0,'f',1) : QString::number(f,'f',fShow<10?1:0));
    }
        bool shortWindow=false;
    for(const auto& trace:spectrumTraces_) shortWindow |= !std::isfinite(trace.thd);
    painter->drawText(QRectF(plot.left(),plot.bottom()+18,plot.width(),14),Qt::AlignHCenter,
        QStringLiteral("Hz")+(shortWindow?tr(" · THD --：统计窗口不足%1个基波周期").arg(spectrumWindow_==1?10:5):QString()));
    for(int i=0;i<=4;++i) {
        const double y=plot.bottom()-plot.height()*i/4;
        painter->setPen(QPen(kGridColor,1)); painter->drawLine(QPointF(plot.left(),y),QPointF(plot.right(),y));
        painter->setPen(kTextColor);
        if(hasV) painter->drawText(QRectF(0,y-7,46,14),Qt::AlignRight,QString::number(maxV*i/4,'g',3));
        if(hasA) painter->drawText(QRectF(plot.right()+6,y-7,46,14),Qt::AlignLeft,QString::number(maxA*i/4*spectrumCurrentFactor,'g',3));
    }
    painter->setPen(kTextColor);
    if(hasV) painter->drawText(QRectF(0,plot.top()-16,46,12),Qt::AlignRight,QStringLiteral("V"));
    if(hasA) painter->drawText(QRectF(plot.right()+6,plot.top()-16,46,12),Qt::AlignLeft,spectrumCurrentUnit);
    painter->save(); painter->setClipRect(plot); painter->setRenderHint(QPainter::Antialiasing,true);
    for(size_t index=0; index<spectrumTraces_.size(); ++index) {
        const auto& trace=spectrumTraces_[index];
        const double maximum=trace.channel>=16 ? maxA : maxV;
        const int last=std::min(int(trace.magnitude.size())-1,int(fShow/trace.binHz));
        // Group adjacent frequency bins by screen space, retaining the strongest bin.
        const double groupPixels=std::max(4.0,double(spectrumTraces_.size())*2.0);
        const int stride=std::max(1,int(std::ceil(groupPixels/plot.width()*fShow/trace.binHz)));
        const double groupWidth=std::min(36.0,trace.binHz*stride/fShow*plot.width()*0.8);
        const double barWidth=groupWidth/spectrumTraces_.size();
        const QColor color=channelColor(trace.channel);
        painter->setPen(Qt::NoPen); painter->setBrush(color);
        for(int k=1;k<=last;k+=stride) {
            const int end=std::min(last+1,k+stride);
            int peakBin=k;
            for(int j=k+1;j<end;++j) if(trace.magnitude[j]>trace.magnitude[peakBin]) peakBin=j;
            const double height=trace.magnitude[peakBin]/maximum*plot.height();
            if(height<0.3) continue;
            const double x=fx((k+(end-k-1)*0.5)*trace.binHz)-groupWidth*0.5+index*barWidth;
            painter->drawRect(QRectF(x,plot.bottom()-height,std::max(0.7,barWidth-0.5),height));
        }
    }
    painter->restore();
    const QFontMetricsF metrics(painter->font());
    // Compact, aligned readings; units stay with each channel's RMS value.
    const double boxWidth=std::min(450.0,plot.width()-12);
    const double rowHeight=metrics.height()+5;
    const QRectF box(plot.right()-boxWidth-6,plot.top()+6,boxWidth,rowHeight*(spectrumTraces_.size()+1)+8);
    painter->fillRect(box,QColor(0x14,0x1c,0x12,0xe8));
    const double fractions[]={0.0,0.34,0.56,0.81,1.0};
    auto cell=[&](int row,int column,const QString& text,const QColor& color) {
        const QRectF rect(box.left()+6+(boxWidth-12)*fractions[column],box.top()+4+row*rowHeight,
                          (boxWidth-12)*(fractions[column+1]-fractions[column])-6,rowHeight);
        painter->setPen(color);
        painter->drawText(rect,(column==0?Qt::AlignLeft:Qt::AlignRight)|Qt::AlignVCenter,
                          metrics.elidedText(text,Qt::ElideRight,int(rect.width())));
    };
    const QStringList headings{tr("通道"),QStringLiteral("f₀ (Hz)"),QStringLiteral("RMS₁"),QStringLiteral("THD")};
    for(int column=0;column<4;++column)cell(0,column,headings[column],QColor(0xac,0xc8,0xb0));
    for(int i=0;i<spectrumTraces_.size();++i) {
        const auto& trace=spectrumTraces_[i];
        const QColor color=channelColor(trace.channel);
        if(i%2==0)painter->fillRect(QRectF(box.left()+2,box.top()+4+(i+1)*rowHeight,boxWidth-4,rowHeight),QColor(255,255,255,9));
        cell(i+1,0,channelName(trace.channel),color);
        cell(i+1,1,(std::isfinite(trace.thd)?QString():QStringLiteral("≈"))+QString::number(trace.f0,'f',2),color);
        cell(i+1,2,QString::number(trace.rms*(trace.channel>=16?spectrumCurrentFactor:1.0),'g',4)
             +(trace.channel>=16?spectrumCurrentUnit:QStringLiteral("V")),color);
        cell(i+1,3,std::isfinite(trace.thd)?QString::number(trace.thd,'f',2)+"%":QStringLiteral("—"),color);
    }
}

// ===== 静态层缓存：网格/坐标轴/图例只在视图参数变化时重画（悬停/统计刷新高频重绘的降载） =====

QString WaveformView::staticLayerKey(double t0, double t1, const QRectF& area) const {
    double v0 = 0, v1 = 0, a0 = 0, a1 = 0;
    valueRangeV(v0, v1);
    valueRangeA(a0, a1);
    QString en;
    for (int ch = 0; ch < 32; ++ch) if (enabled_[ch]) en += QString::number(ch) + (hidden_[ch] ? QLatin1Char('h') : QLatin1Char('v')) + QLatin1Char(',');
    return QStringLiteral("%1|%2|%3|%4|%5|%6|%7|%8x%9|%10|%11|%12|%13|%14|%15|%16")
        .arg(t0, 0, 'f', 6).arg(t1, 0, 'f', 6).arg(v0).arg(v1).arg(a0).arg(a1)
        .arg(area.width(), 0, 'f', 0).arg(area.height(), 0, 'f', 0)
        .arg(timeBase_).arg(mainChannel_).arg(vRef_).arg(iRef_)
        .arg(int(frozen_)).arg(int(follow_)).arg(int(spectrumMode_)).arg(en)
        + QStringLiteral("|%1|%2|%3|%4").arg(startEpochMs_).arg(lastRate_).arg(window()?window()->devicePixelRatio():1.0).arg(trendMode_);
}

void WaveformView::renderStaticLayer(QPainter* source, double t0, double t1, const QRectF& area) {
    const qreal dpr = window() ? window()->devicePixelRatio() : 1.0;
    QPixmap pm(qRound(area.width() * dpr), qRound(area.height() * dpr));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setFont(source->font());
    plotRect(); // 图例命中区在 drawLegend 中重建，先按当前布局绘制
    if (!spectrumMode_) drawAxes(&p, plotRect(), t0, t1); // 频谱模式X轴为频率（drawSpectrum自绘），不画时间轴
    drawLegend(&p, plotRect());
    p.end();
    staticLayer_ = pm;
    staticKey_ = staticLayerKey(t0, t1, area);
}

bool WaveformView::exportPng(const QUrl& fileUrl) {
    // 方案演进：grabToImage对QQuickPaintedItem离屏抓取为空（Qt纹理限制）；直接paint(&p)到QImage同样为空
    // （PaintedItem的paint依赖场景图侧状态）。最终采用窗口同步抓取后按item场景矩形裁剪，稳定可靠。
    QQuickWindow* win = window();
    if (!win || width() <= 0 || height() <= 0) return false;
    const QImage shot = win->grabWindow(); // 物理像素（含DPR）
    if (shot.isNull()) return false;
    const QRectF scene = mapRectToScene(QRectF(0, 0, width(), height()));
    const qreal dpr = win->devicePixelRatio();
    QRect rc(qRound(scene.left() * dpr), qRound(scene.top() * dpr),
             qRound(scene.width() * dpr), qRound(scene.height() * dpr));
    rc = rc.intersected(shot.rect());
    if (rc.isEmpty()) return false;
    return shot.copy(rc).save(fileUrl.toLocalFile(), "PNG");
}

void WaveformView::paint(QPainter* painter) {
    const QRectF area = boundingRect();
    painter->fillRect(area, kBgColor);

    const QRectF plot = plotRect();
    if (plot.width() <= 0 || plot.height() <= 0) return;

    double t0 = 0, t1 = 0, v0 = 0, v1 = 0, a0 = 0, a1 = 0;
    timeRange(t0, t1);
    valueRangeV(v0, v1);
    valueRangeA(a0, a1);
    const double spanT = t1 - t0, spanV = v1 - v0, spanA = a1 - a0;
    const auto mapX = [&](double t) { return plot.left() + (t - t0) / spanT * plot.width(); };
    const auto mapYV = [&](double val) { return plot.bottom() - (val - v0) / spanV * plot.height(); };
    const auto mapYA = [&](double val) { return plot.bottom() - (val - a0) / spanA * plot.height(); };

    // 静态层（背景/网格/轴/图例）走缓存，视图参数变化才重画
    const QString keyNow = staticLayerKey(t0, t1, area);
    if (staticLayer_.isNull() || keyNow != staticKey_) renderStaticLayer(painter, t0, t1, area);
    painter->drawPixmap(QPointF(0, 0), staticLayer_);

    if (trendMode_) {
        drawTrend(painter, plot, t0, t1);
        drawMeasurements(painter, plot);
        return;
    }
    if (spectrumMode_) {
        drawSpectrum(painter, plot);
        return;
    }

    // 图例已并入静态缓存层（legendRects_ 命中区在渲染时重建）

    // 悬停十字读数：双轴时同屏给出V与A
    if (hovering_) {
        const double cursorT = timeAt(hoverPos_.x());
        painter->setPen(QPen(QColor(0x88, 0xaa, 0x90), 1, Qt::DashLine));
        painter->drawLine(QPointF(hoverPos_.x(), plot.top()), QPointF(hoverPos_.x(), plot.bottom()));
        painter->drawLine(QPointF(plot.left(), hoverPos_.y()), QPointF(plot.right(), hoverPos_.y()));
        QString text = axisTimeText(cursorT) + QStringLiteral("  V=") + QString::number(valueAtV(hoverPos_.y()), 'f', 4);
        if (anyCurrentAxis())
            text += QStringLiteral("  %1=").arg(currentDisplayUnit()) + QString::number(valueAtA(hoverPos_.y())*currentDisplayFactor(), 'f', 4);
        const QFontMetricsF metrics(painter->font());
        const QRectF box(hoverPos_.x() + 8, hoverPos_.y() - 22,
                         metrics.horizontalAdvance(text) + 10, metrics.height() + 4);
        painter->fillRect(box, QColor(0x10, 0x1c, 0x12, 0xd0));
        painter->setPen(kTextColor);
        painter->drawText(box.adjusted(5, 2, -5, -2), Qt::AlignVCenter, text);
    }

    bool hasVisibleData=false;
    for(int ch=0;ch<32;++ch) if(enabled_[ch] && !displaySeries(ch).isEmpty()) { hasVisibleData=true; break; }
    if (!hasVisibleData) {
        painter->setPen(kTextColor);
        painter->drawText(plot, Qt::AlignCenter, tr("等待数据…（开始采集后显示已选通道）"));
        return;
    }

    painter->save();
    painter->setClipRect(plot);
    painter->setRenderHint(QPainter::Antialiasing, true);
    for (int ch=0; ch<32; ++ch) {
        if (!enabled_[ch] || hidden_[ch]) continue;
        const auto& points=displaySeries(ch);
        if (points.isEmpty()) continue;
        QPen pen(channelColor(ch), 1.0);
        pen.setCosmetic(true);
        painter->setPen(pen);
        int lo=0, hi=points.size();
        while(lo<hi) { int mid=(lo+hi)/2; if(points[mid].x()<t0) lo=mid+1; else hi=mid; }
        const int first=std::max(0,lo-1);
        lo=first; hi=points.size();
        while(lo<hi) { int mid=(lo+hi)/2; if(points[mid].x()<=t1) lo=mid+1; else hi=mid; }
        const int end=std::min(points.size(),lo+1);
        const int stride=std::max(1,int((end-first)/std::max(1.0,plot.width()*2)));
        const auto mapPoint=[&](const QPointF& point) { return QPointF(mapX(point.x()),ch>=16?mapYA(point.y()):mapYV(point.y())); };
        QPainterPath path;
        bool started=false;
        const auto add=[&](int index) {
            const QPointF point=mapPoint(points[index]);
            if (!std::isfinite(point.x()) || !std::isfinite(point.y())) { started=false; return; }
            if(started) path.lineTo(point); else { path.moveTo(point); started=true; }
        };
        for(int i=first;i<end;i+=stride) {
            const int last=std::min(end,i+stride)-1;
            int minIndex=i,maxIndex=i;
            for(int j=i+1;j<=last;++j) { if(points[j].y()<points[minIndex].y()) minIndex=j; if(points[j].y()>points[maxIndex].y()) maxIndex=j; }
            add(i);
            if(minIndex<maxIndex) { add(minIndex); add(maxIndex); } else { add(maxIndex); add(minIndex); }
            if(last!=i) add(last);
        }
        painter->drawPath(path);
    }
    painter->restore();

    if (cursorsVisible_) drawCursors(painter, plot, t0, t1);
    drawMeasurements(painter, plot);
}
