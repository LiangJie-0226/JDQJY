#include "ConfigPaths.h"
#include "ChannelCalibration.h"
#include <QCoreApplication>
#include <QFile>
#include <QSaveFile>
#include <QHash>
#include <QString>
#include <cmath>

ChannelCalibration::ChannelCalibration(QObject* parent) : QObject(parent) {
    for (int i = 0; i < kChannelCount; ++i) { k_[i] = 1.0; b_[i] = 0.0; }
    load();
}

QString ChannelCalibration::channelName(int channel) {
    if (channel < 0 || channel >= kChannelCount)
        return QStringLiteral("AI%1").arg(channel, 2, 10, QChar('0'));
    const QString ai = QStringLiteral("AI%1").arg(channel, 2, 10, QChar('0'));
    return channel < 16
        ? tr("电压%1(%2)").arg(channel + 1).arg(ai)
        : tr("电流%1(%2)").arg(channel - 15).arg(ai);
}

void ChannelCalibration::set(int channel, double k, double b) {
    if (channel < 0 || channel >= kChannelCount || !std::isfinite(k) || !std::isfinite(b) || k <= 0) return;
    if (std::abs(k_[channel] - k) < 1e-12 && std::abs(b_[channel] - b) < 1e-12) return;
    k_[channel] = k;
    b_[channel] = b;
    emit calibrationChanged();
}

void ChannelCalibration::reset(int channel) {
    if (channel == -1) {
        for (int i = 0; i < kChannelCount; ++i) { k_[i] = 1.0; b_[i] = 0.0; }
    } else if (channel >= 0 && channel < kChannelCount) {
        if (k_[channel] == 1.0 && b_[channel] == 0.0) return;
        k_[channel] = 1.0;
        b_[channel] = 0.0;
    } else {
        return;
    }
    emit calibrationChanged();
}

QString ChannelCalibration::filePath() const {
    return ConfigPaths::filePath(QStringLiteral("calibration.ini"));
}

bool ChannelCalibration::load() {
    QFile file(filePath());
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return false; // 无文件=全默认
    QHash<QString, QString> kv;
    while (!file.atEnd()) {
        const QString line = QString::fromUtf8(file.readLine()).trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')) || line.startsWith(QLatin1Char('['))) continue;
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0) continue;
        kv.insert(line.left(eq).toUpper(), line.mid(eq + 1));
    }
    bool changed = false;
    for (int i = 0; i < kChannelCount; ++i) {
        const QString suffix = QString::number(i).rightJustified(2, QLatin1Char('0'));
        bool okK = false, okB = false;
        const double k = kv.value(QStringLiteral("K") + suffix, QStringLiteral("1")).toDouble(&okK);
        const double b = kv.value(QStringLiteral("B") + suffix, QStringLiteral("0")).toDouble(&okB);
        if (okK && std::isfinite(k) && k > 0 && k_[i]!=k) { k_[i] = k; changed = true; }
        if (okB && std::isfinite(b) && b_[i]!=b) { b_[i] = b; changed = true; }
    }
    if (changed) emit calibrationChanged(); // 构造期无监听者，安全
    return true;
}

bool ChannelCalibration::save() const {
    QSaveFile file(filePath());
    if (!file.open(QIODevice::WriteOnly)) return false;
    QString text = QStringLiteral(
        "# JY5323通道线性校准：显示值 y = K·x + B（x=原始电压V）\n"
        "# K=增益/变比（如钳表1V=10A填10），B=零漂/偏置；前16路电压通道、后16路电流通道\n"
        "[Calibration]\n");
    for (int i = 0; i < kChannelCount; ++i) {
        const QString suffix = QString::number(i).rightJustified(2, QLatin1Char('0'));
        text += QStringLiteral("K%1=%2\nB%3=%4\n")
                    .arg(suffix).arg(k_[i], 0, 'g', 17).arg(suffix).arg(b_[i], 0, 'g', 17);
    }
    const auto bytes=text.toUtf8();
    return file.write(bytes)==bytes.size() && file.commit();
}
