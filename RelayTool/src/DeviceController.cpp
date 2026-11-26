#include "DeviceController.h"
#include <QSettings>
#include <QInputDevice>
#include <QTimer>

DeviceController::DeviceController(QObject* parent) : AcquisitionEngine(parent) {
    QSettings s(QStringLiteral("JY5323"), QStringLiteral("App"));
    const QString density = s.value(QStringLiteral("uiDensity"), QStringLiteral("auto")).toString();
    if (density == QStringLiteral("desktop") || density == QStringLiteral("touch")) uiDensity_ = density;
    const auto refreshInputDevices = [this] {
        bool available = false;
        for (const auto* device : QInputDevice::devices())
            if (device->type() == QInputDevice::DeviceType::TouchScreen) { available = true; break; }
        if (available == touchAvailable_) return;
        const bool previous = touchUi();
        touchAvailable_ = available;
        emit touchAvailableChanged();
        if (previous != touchUi()) emit touchUiChanged();
    };
    refreshInputDevices();
    auto* inputTimer = new QTimer(this);
    inputTimer->setInterval(2000);
    connect(inputTimer, &QTimer::timeout, this, refreshInputDevices);
    inputTimer->start();
    themeDark_ = s.value(QStringLiteral("themeDark"), false).toBool();
    language_ = s.value(QStringLiteral("language"), QStringLiteral("zh")).toString();
    setRecordFormat(s.value(QStringLiteral("recordFormat"), 0).toInt()); // 记录格式归引擎使用，持久化在门面
    connect(this, &DeviceController::recordFormatChanged, this, [this] {
        QSettings(QStringLiteral("JY5323"), QStringLiteral("App")).setValue(QStringLiteral("recordFormat"), recordFormat());
    });
}

void DeviceController::setThemeDark(bool dark) {
    if (themeDark_ == dark) return;
    themeDark_ = dark;
    QSettings(QStringLiteral("JY5323"), QStringLiteral("App")).setValue(QStringLiteral("themeDark"), dark);
    emit themeDarkChanged();
}

void DeviceController::setLanguage(const QString& lang) {
    const QString l = (lang == QStringLiteral("en")) ? QStringLiteral("en") : QStringLiteral("zh");
    if (language_ == l) return;
    language_ = l;
    QSettings(QStringLiteral("JY5323"), QStringLiteral("App")).setValue(QStringLiteral("language"), l);
    emit languageChanged(l);
}

void DeviceController::setUiDensity(const QString& density) {
    if (density != QStringLiteral("auto") && density != QStringLiteral("desktop") && density != QStringLiteral("touch")) return;
    if (uiDensity_ == density) return;
    const bool previous = touchUi();
    uiDensity_ = density;
    QSettings(QStringLiteral("JY5323"), QStringLiteral("App")).setValue(QStringLiteral("uiDensity"), density);
    emit uiDensityChanged();
    if (previous != touchUi()) emit touchUiChanged();
}
