#include "ConfigPaths.h"
#include "AlarmEngine.h"
#include "WaveformView.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QSaveFile>
#include <cmath>

namespace {
bool validConfig(const AlarmEngine::Config& c) {
    return std::isfinite(c.low) && std::isfinite(c.high) && c.low<c.high
        && std::isfinite(c.deadband) && c.deadband>=0 && c.deadband<=c.high*0.5-c.low*0.5
        && c.delayBlocks>=1 && c.delayBlocks<=1000000;
}
}

AlarmEngine::AlarmEngine(QObject* parent) : QObject(parent) {
    load();
}

void AlarmEngine::setConfig(int channel, const Config& c) {
    if (channel < 0 || channel >= kChannelCount || !validConfig(c)) return;
    overCount_[channel] = 0;
    cfg_[channel] = c;
    if (!c.enable && active_[channel]) { // 关闭即消警
        active_[channel] = false;
        overCount_[channel] = 0;
        emit activeChanged();
    }
    save();
}

void AlarmEngine::checkRange(int channel, double vmin, double vmax) {
    if (channel < 0 || channel >= kChannelCount || !cfg_[channel].enable
        || !std::isfinite(vmin) || !std::isfinite(vmax) || vmin>vmax) return;
    const Config& c = cfg_[channel];
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const bool overLow = vmin < c.low;
    const bool overHigh = vmax > c.high;
    if (active_[channel]) {
        // 恢复判定：整块回到 [low+db, high-db] 内
        const bool inBand = vmin >= c.low + c.deadband && vmax <= c.high - c.deadband;
        if (inBand) {
            active_[channel] = false;
            overCount_[channel] = 0;
            appendEvent(channel, activeKind_[channel], false, activeKind_[channel]==2?vmax:vmin, activeKind_[channel]==2?c.high-c.deadband:c.low+c.deadband);
            emit activeChanged();
            emit eventsChanged();
        }
        return;
    }
    if (overLow || overHigh) {
        if (++overCount_[channel] >= qMax(1, c.delayBlocks)) {
            active_[channel] = true;
            activeKind_[channel] = overHigh ? 2 : 1; // 同时越上下限取上限
            activeSince_[channel] = now;
            appendEvent(channel, activeKind_[channel], true, activeKind_[channel]==2?vmax:vmin, activeKind_[channel]==2?c.high:c.low);
            emit activeChanged();
            emit eventsChanged();
        }
    } else {
        overCount_[channel] = 0;
    }
}

void AlarmEngine::appendEvent(int channel, int kind, bool active, double value, double limit) {
    Event e{QDateTime::currentMSecsSinceEpoch(), channel, kind, active, value, limit};
    events_.prepend(e);
    while (events_.size() > 500) events_.removeLast();
}

QString AlarmEngine::isoTime(qint64 ms) const {
    return QDateTime::fromMSecsSinceEpoch(ms).time().toString(QStringLiteral("HH:mm:ss.zzz"));
}

QVariantList AlarmEngine::events() const {
    QVariantList list;
    list.reserve(events_.size());
    for (const Event& e : events_) {
        QVariantMap m;
        m[QStringLiteral("time")] = isoTime(e.ms);
        m[QStringLiteral("name")] = WaveformView::channelName(e.channel);
        m[QStringLiteral("kind")] = e.kind == 2 ? tr("上限") : tr("下限");
        m[QStringLiteral("active")] = e.active;
        m[QStringLiteral("kindId")] = e.kind;
        m[QStringLiteral("value")] = e.value;
        m[QStringLiteral("limit")] = e.limit;
        m[QStringLiteral("channel")] = e.channel;
        list.append(m);
    }
    return list;
}

QVariantList AlarmEngine::activeList() const {
    QVariantList list;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (int ch = 0; ch < kChannelCount; ++ch) {
        if (!active_[ch]) continue;
        QVariantMap m;
        m[QStringLiteral("name")] = WaveformView::channelName(ch);
        m[QStringLiteral("kind")] = activeKind_[ch] == 2 ? tr("上限") : tr("下限");
        m[QStringLiteral("since")] = isoTime(activeSince_[ch]);
        m[QStringLiteral("secs")] = double(now - activeSince_[ch]) / 1000.0;
        list.append(m);
    }
    return list;
}

int AlarmEngine::activeCount() const {
    int n = 0;
    for (int ch = 0; ch < kChannelCount; ++ch) n += active_[ch] ? 1 : 0;
    return n;
}

void AlarmEngine::clearEvents() {
    events_.clear();
    emit eventsChanged();
}

QString AlarmEngine::filePath() const {
    return ConfigPaths::filePath(QStringLiteral("alarm.ini"));
}

bool AlarmEngine::load() {
    QFile file(filePath());
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return false;
    QHash<QString, QString> kv;
    while (!file.atEnd()) {
        const QString line = QString::fromUtf8(file.readLine()).trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')) || line.startsWith(QLatin1Char('['))) continue;
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0) continue;
        kv.insert(line.left(eq).toUpper(), line.mid(eq + 1));
    }
    for (int i = 0; i < kChannelCount; ++i) {
        const QString s = QString::number(i).rightJustified(2, QLatin1Char('0'));
        Config c;
        bool enableOk=false,lowOk=false,highOk=false,deadOk=false,delayOk=false;
        c.enable = kv.value(QStringLiteral("E") + s,QStringLiteral("0")).toInt(&enableOk)!=0;
        c.low = kv.value(QStringLiteral("L") + s,QStringLiteral("-10")).toDouble(&lowOk);
        c.high = kv.value(QStringLiteral("H") + s,QStringLiteral("10")).toDouble(&highOk);
        c.deadband = kv.value(QStringLiteral("D") + s,QStringLiteral("0")).toDouble(&deadOk);
        c.delayBlocks = kv.value(QStringLiteral("T") + s,QStringLiteral("5")).toInt(&delayOk);
        if(enableOk && lowOk && highOk && deadOk && delayOk && validConfig(c)) cfg_[i]=c;
    }
    return true;
}

bool AlarmEngine::save() const {
    QSaveFile file(filePath());
    if (!file.open(QIODevice::WriteOnly)) return false;
    QString text = QStringLiteral(
        "# JY5323报警限值：E=启用 L=下限 H=上限 D=死区 T=延时块数（每块≈100ms）\n"
        "[Alarm]\n");
    for (int i = 0; i < kChannelCount; ++i) {
        const QString s = QString::number(i).rightJustified(2, QLatin1Char('0'));
        const Config& c = cfg_[i];
        text += QStringLiteral("E%1=%2\nL%3=%4\nH%5=%6\nD%7=%8\nT%9=%10\n")
                    .arg(s).arg(c.enable ? 1 : 0).arg(s).arg(c.low, 0, 'f', 6)
                    .arg(s).arg(c.high, 0, 'f', 6).arg(s).arg(c.deadband, 0, 'f', 6)
                    .arg(s).arg(c.delayBlocks);
    }
    const auto bytes=text.toUtf8();
    return file.write(bytes)==bytes.size() && file.commit();
}
