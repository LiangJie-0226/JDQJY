#pragma once
#include "engine/AcquisitionEngine.h"
#include <QObject>

/** @brief QML门面（view侧）：在 AcquisitionEngine（采集会话状态机）之上，
 * 附加界面偏好——深色主题/语言/记录格式的 QSettings("JY5323/App") 持久化。
 * QML 上下文名保持 ctrl，界面代码零改动。 */
class DeviceController : public AcquisitionEngine {
    Q_OBJECT
    Q_PROPERTY(QString uiDensity READ uiDensity WRITE setUiDensity NOTIFY uiDensityChanged)
    Q_PROPERTY(bool touchUi READ touchUi NOTIFY touchUiChanged)
    Q_PROPERTY(bool touchAvailable READ touchAvailable NOTIFY touchAvailableChanged)
    Q_PROPERTY(bool themeDark READ themeDark WRITE setThemeDark NOTIFY themeDarkChanged)
    Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY languageChanged) ///< "zh"默认 / "en"

public:
    explicit DeviceController(QObject* parent = nullptr);

    QString uiDensity() const { return uiDensity_; }
    bool touchUi() const { return uiDensity_ == QStringLiteral("touch") || (uiDensity_ == QStringLiteral("auto") && touchAvailable_); }
    bool touchAvailable() const { return touchAvailable_; }
    void setUiDensity(const QString& density);
    bool themeDark() const { return themeDark_; }
    QString language() const { return language_; }
    void setThemeDark(bool dark);
    void setLanguage(const QString& lang);

signals:
    void uiDensityChanged();
    void touchUiChanged();
    void touchAvailableChanged();
    void themeDarkChanged();
    void languageChanged(const QString& lang);

private:
    void persist(const char* key, const QVariant& value); ///< 统一写 QSettings("JY5323","App")

    QString uiDensity_ = QStringLiteral("auto");
    bool touchAvailable_ = false;
    bool themeDark_ = false;
    QString language_ = QStringLiteral("zh");
};
