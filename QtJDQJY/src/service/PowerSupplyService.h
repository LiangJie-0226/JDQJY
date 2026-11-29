/**
 * @file PowerSupplyService.h
 * @brief 程控电源串口控制服务。
 *
 * 本服务封装串口和SCPI文本协议，对界面与任务编排层只暴露“准备目标电压”
 * 等业务接口。界面不得直接拼接SCPI命令，从而保证通信细节集中维护。
 */
#ifndef POWERSUPPLYSERVICE_H
#define POWERSUPPLYSERVICE_H

#include <QObject>
#include <QElapsedTimer>
#include <QStringList>

class QSerialPort;
class QTimer;

/** @brief 程控电源的串口、设压、读压及稳定判定服务。 */
class PowerSupplyService final : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief 创建公共电源服务并建立串口、轮询和超时信号连接。
     * @param slot 保留的配置索引，当前共用一台电源，传0。
     * @param parent Qt父对象。
     */
    explicit PowerSupplyService(int slot, QObject *parent = nullptr);

    /** @brief 返回本服务保留的配置索引。 */
    int slot() const;
    bool simulationEnabled() const { return m_simulationEnabled; }

    /** @brief 返回当前Windows系统枚举到的串口名称。 */
    QStringList availablePorts() const;

    /** @brief 从Settings重新加载串口及稳定判定参数。 */
    void reloadSettings();

    /** @brief 打开配置的串口；失败原因通过errorOccurred信号上报。 */
    bool open();

    /** @brief 关闭串口并取消当前电压准备过程。 */
    void close();

    /** @brief 返回串口当前是否已经打开。 */
    bool isOpen() const;

    /**
     * @brief 进入远程模式、开启输出、设置目标电压并轮询实测电压。
     * @param targetVoltageV 目标电压，单位V。
     * @return 成功启动返回true；参数或串口错误返回false。
     */
    bool prepareVoltage(double targetVoltageV);

    /** @brief 取消当前稳定等待，但不主动关闭电源输出。 */
    void cancelPreparation();

    /** @brief 关闭电源输出，用于任务取消或安全收尾。 */
    bool disableOutput();

    /** @brief 返回最近一次解析到的实测电压，单位V。 */
    double measuredVoltage() const;

signals:
    void simulationModeChanged(bool enabled);
    void preparationStarted(double targetVoltageV);
    /** @brief 串口开关状态发生变化。 */
    void openedChanged(bool opened);

    /** @brief 解析到新的实测电压，单位V。 */
    void measuredVoltageChanged(double voltageV);

    /** @brief 实测电压连续达到容差范围，可以继续启动继电器任务。 */
    void voltageReady(double targetVoltageV, double measuredVoltageV);

    /** @brief 电压准备过程失败，调用方应停止后续任务启动。 */
    void preparationFailed(const QString &reason);

    /** @brief 供统一连接日志窗口显示的程控电源日志。 */
    void logGenerated(const QString &message);

    /** @brief 串口或SCPI处理错误。 */
    void errorOccurred(const QString &message);

private:
    /** @brief 向电源写入一条以LF结束的SCPI命令。 */
    bool writeCommand(const QString &command);

    /** @brief 发送一次实测电压查询。 */
    bool queryVoltage();

    /** @brief 读取串口缓存，并逐行解析电压响应。 */
    void handleReadyRead();

    /** @brief 处理一行完整的SCPI响应。 */
    void handleResponseLine(const QString &line);

    /** @brief 轮询定时器到期时查询电压。 */
    void handlePollTimeout();

    /** @brief 总等待超时后终止准备过程。 */
    void handlePreparationTimeout();

    /** @brief 从SCPI响应中提取第一个合法浮点电压。 */
    static bool tryParseVoltage(const QString &line, double *voltageV);

    bool m_simulationEnabled = false;
    bool m_simulationOpen = false;
    bool m_outputEnabled = false;
    int m_simulationRiseMs = 300;
    QString m_simulationScenario;
    double m_simulationStartVoltage = 0.0;
    QElapsedTimer m_simulationClock;
    quint64 m_preparationGeneration = 0;
    QSerialPort *m_serial = nullptr;       ///< Qt串口对象，由本服务持有。
    QTimer *m_pollTimer = nullptr;         ///< 实测电压查询定时器。
    QTimer *m_timeoutTimer = nullptr;      ///< 电压准备总超时定时器。
    QByteArray m_receiveBuffer;            ///< 尚未形成完整行的接收缓存。

    int m_slot = -1;                       ///< 保留的配置索引。
    QString m_portName;                    ///< 公共程控电源的串口名。
    qint32 m_baudRate = 9600;              ///< 配置的串口波特率。
    double m_voltageToleranceV = 0.05;     ///< 到达目标的允许误差，单位V。
    int m_readyTimeoutMs = 10000;          ///< 等待目标电压的最长时间。
    int m_pollIntervalMs = 200;            ///< 实测电压轮询周期。
    int m_requiredStableSamples = 3;       ///< 连续合格样本数，抑制瞬时误判。

    double m_targetVoltageV = 0.0;         ///< 当前目标电压，单位V。
    double m_measuredVoltageV = 0.0;       ///< 最近实测电压，单位V。
    int m_stableSampleCount = 0;           ///< 当前连续落入容差的样本数。
    bool m_preparing = false;              ///< 是否正在等待目标电压稳定。
    bool m_useFallbackQuery = false;        ///< 主读压命令不支持时切换为设定值查询命令。
};

#endif // POWERSUPPLYSERVICE_H
