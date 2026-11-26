#pragma once
#include <QObject>
#include <QVariantList>

/** @brief 报警限值引擎（独立模型类）：32路上下限 + 死区回差 + 延时确认。
 *
 * 喂值 checkRange(channel, min, max)（块内极值口径，捕获毛刺）；
 * 状态机：正常 →（连续 delayBlocks 块越限）→ 激活；激活 →（值回到死区内）→ 恢复。
 * 事件与激活列表以 QVariantList 暴露给 QML；配置持久化 alarm.ini。
 * 图例红闪由 isActive(channel) 查询。 */
class AlarmEngine : public QObject {
    Q_OBJECT
public:
    static constexpr int kChannelCount = 32;

    struct Config {
        bool enable = false;
        double low = -10, high = 10;   ///< 上下限（校准后的工程量）
        double deadband = 0;           ///< 死区/回差（恢复需回到限值内侧 deadband）
        int delayBlocks = 5;           ///< 连续越限块数才激活（每块≈100ms，即延时≈0.5s）
    };

    explicit AlarmEngine(QObject* parent = nullptr);

    Config config(int channel) const { return channel>=0 && channel<kChannelCount ? cfg_[channel] : Config{}; }
    void setConfig(int channel, const Config& c);
    bool isActive(int channel) const { return channel>=0 && channel<kChannelCount && active_[channel]; }

    /** @brief 用一块数据的极值检查（越限判定取块内任意值越限；恢复判定取整块都在带内）。 */
    void checkRange(int channel, double vmin, double vmax);

    QVariantList events() const;        ///< 历史事件（新在前，上限500）：{time,channel,kind,active}
    QVariantList activeList() const;    ///< 当前激活：{channel,sinceMs,kind}
    int activeCount() const;

    QString filePath() const;           ///< EXE目录/alarm.ini
    bool load();
    bool save() const;
    void clearEvents();

signals:
    void eventsChanged();
    void activeChanged();

private:
    void appendEvent(int channel, int kind, bool active, double value, double limit);
    QString isoTime(qint64 ms) const;

    Config cfg_[kChannelCount];
    int overCount_[kChannelCount] = {};   ///< 连续越限块计数（延时确认）
    bool active_[kChannelCount] = {};     ///< 激活状态
    int activeKind_[kChannelCount] = {};  ///< 1=下限 2=上限
    qint64 activeSince_[kChannelCount] = {};
    struct Event { qint64 ms; int channel, kind; bool active; double value, limit; };
    QVector<Event> events_;
};
