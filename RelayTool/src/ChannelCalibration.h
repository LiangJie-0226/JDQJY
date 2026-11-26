#pragma once
#include <QObject>

/** @brief 32 路通道线性校准模型（独立于视图，便于复用与测试）。
 *
 * 职责：每通道 y = k·x + b 系数表、calibration.ini 持久化、通道元数据（命名/类型）。
 * 变化经 calibrationChanged 通知视图刷新（波形/统计/校准页输入框）。
 *
 * 通道语义：前 16 路（AI00~AI15）=电压通道，后 16 路（AI16~AI31）=电流通道；
 * 电流通道的 k 即传感器变比（如钳表 1V=10A 填 10）、b 为零漂。 */
class ChannelCalibration : public QObject {
    Q_OBJECT
public:
    static constexpr int kChannelCount = 32;

    explicit ChannelCalibration(QObject* parent = nullptr);

    /** 通道显示名：电压1(AI00)…电压16(AI15)、电流1(AI16)…电流16(AI31)。 */
    static QString channelName(int channel);
    /** 类型后缀：电压路 "V"、电流路 "A"（用于轴单位/CSV列名/图例标记）。 */
    static QString unitOf(int channel) { return channel >= 16 ? QStringLiteral("A") : QStringLiteral("V"); }

    double k(int channel) const { return channel>=0 && channel<kChannelCount ? k_[channel] : 1.0; }
    double b(int channel) const { return channel>=0 && channel<kChannelCount ? b_[channel] : 0.0; }
    void set(int channel, double k, double b);   ///< 单通道（相同值不触发信号）
    void reset(int channel = -1);                ///< -1=全部复位为 1/0

    QString filePath() const;                    ///< EXE目录/calibration.ini
    bool load();                                 ///< 启动时调用；无文件=全默认
    bool save() const;

signals:
    void calibrationChanged();

private:
    double k_[kChannelCount];
    double b_[kChannelCount];
};
