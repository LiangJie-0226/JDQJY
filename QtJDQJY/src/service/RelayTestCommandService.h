/**
 * @file RelayTestCommandService.h
 * @brief 继电器测试命令服务——将 UI 高层意图转换为 BACP START_TEST 命令并发送。
 */
#ifndef RELAYTESTCOMMANDSERVICE_H
#define RELAYTESTCOMMANDSERVICE_H

#include <QObject>
#include <QMap>
#include "model/RelayTestProfile.h"
#include "protocol/BacpRelayTestCodec.h"

class DeviceConnectionService;

/**
 * @brief 继电器测试命令服务。
 *
 * 该服务把UI的高层"启动试验"意图和三种模式转换为BACP命令，并通过连接服务
 * 发送；UI无需接触命令码、字节序、CRC或线路帧。
 */
class RelayTestCommandService final : public QObject
{
    Q_OBJECT
public:
    /**
     * @brief 构造测试命令服务。
     * @param connection 已初始化的设备连接服务指针。
     * @param parent 父对象（默认 nullptr）。
     */
    explicit RelayTestCommandService(DeviceConnectionService *connection,
                                     QObject *parent = nullptr);

    /**
     * @brief 向指定嵌入式槽位发送三模式共用开始命令。
     * @param slot 零基设备槽位。
     * @param taskId 非零任务号。
     * @param testMode 测试模式：1=步进升压/降压，2=额定电压综合，3=老化。
     * @param errorText 失败时返回可显示的中文原因，可为空。
     * @return 成功写入TCP发送缓冲区返回true。
     */
    bool startTest(int slot,
                   quint32 taskId,
                   quint8 testMode,
                   const RelayTestProfile &profile,
                   QString *errorText = nullptr);

    /** @brief 向指定槽位发送 POWER_APPLIED，回送电源到位结果。 */
    bool sendPowerApplied(int slot,
                          quint32 taskId,
                          quint32 requestId,
                          qint32 targetVoltageMv,
                          qint32 actualVoltageMv,
                          quint8 applied,
                          QString *errorText = nullptr);

    /**
     * @brief 向指定槽位发送 STEP_SEQUENCE_END(0x27)，结束Qt主控步进扫描。
     * @param slot 零基设备槽位。
     * @param taskId 非零任务号。
     * @param lastActualMv 扫描末点电源实测电压（mV），仅供固件日志。
     * @param errorText 失败时返回可显示的中文原因，可为空。
     * @return 成功写入TCP发送缓冲区返回true。
     */
    bool sendStepSequenceEnd(int slot,
                             quint32 taskId,
                             qint32 lastActualMv,
                             QString *errorText = nullptr);

    /** @brief 向指定槽位发送幂等停止命令。 */
    bool stopTest(int slot, quint32 taskId, quint8 reason,
                  QString *errorText = nullptr);

    /** @brief 查询指定任务；taskId为0时查询MCU当前任务。 */
    bool requestTestStatus(int slot, quint32 taskId = 0U,
                           QString *errorText = nullptr);

signals:
    /**
     * @brief 输出一个槽位启动协议链的阶段日志。
     * @param slot 零基槽位编号。
     * @param taskId 当前协议任务号。
     * @param message 已包含阶段名称和关键校验字段的中文日志。
     */
    void commandLogGenerated(int slot, quint32 taskId, const QString &message);

    /** @brief MCU已接受任务，或确认该任务是已存在的幂等重复请求。 */
    void testStartAccepted(int slot, quint32 taskId, quint8 testMode);
    /** @brief MCU拒绝开始任务，或即时应答超时。 */
    void testStartRejected(int slot, quint32 taskId, quint8 result,
                           const QString &reason);
    /** @brief 收到MCU异步指标结果，单位和值保持BACP定点定义。 */
    void metricResultReceived(int slot,
                              const BacpRelayTestCodec::MetricResult &result);

    /** @brief 收到MCU异步状态事件。 */
    void stateChangedReceived(int slot,
                              const BacpRelayTestCodec::StateChanged &state);

    /** @brief 收到MCU最终结论。 */
    void testFinishedReceived(int slot,
                              const BacpRelayTestCodec::TestFinished &finished);

    /** @brief 收到MCU电源设置请求。 */
    void powerRequestReceived(int slot,
                              const BacpRelayTestCodec::PowerRequest &request);

    /** @brief 收到MCU保护/流程故障事件。 */
    void faultEventReceived(int slot,
                            const BacpRelayTestCodec::FaultEvent &fault);

private slots:
    /** @brief 将指定槽位TCP字节交给开始应答及指标结果流式解析器。 */
    void onRawDataReceived(int slot, const QByteArray &data);

private:
    /** @brief 已发送配置和计划、正在等待综合校验应答的上下文。 */
    struct PendingValidation
    {
        quint32 taskId = 0U;
        quint32 configCrc32 = 0U;
        quint8 testMode = 0U;
        quint8 sequence = 0U;
        quint8 retryCount = 0U; ///< AMC首帧尚未就绪时已经执行的重试次数。
    };

    /** @brief 一个槽位当前等待MCU确认的开始请求。 */
    struct PendingStart
    {
        quint32 taskId = 0U;
        quint8 testMode = 0U;
        quint8 sequence = 0U;
    };

    /** @brief 将协议投递结果转换为界面可显示的中文原因。 */
    static QString submitResultText(quint8 result);
    /** @brief 将综合校验错误码转换为可显示原因。 */
    static QString validationErrorText(quint16 errorCode, quint32 detail);
    /** @brief 在综合校验总超时内重新请求AMC测量快照就绪状态。 */
    void retryValidation(int slot, quint32 taskId);
    /** @brief 综合校验通过后发送真正的START_TEST并建立ACK超时。 */
    bool sendStartAfterValidation(int slot,
                                  const PendingValidation &validation,
                                  QString *errorText = nullptr);

    DeviceConnectionService *m_connection = nullptr;  ///< 设备连接服务，负责 TCP 通信。
    quint8 m_sequence = 0U;                           ///< BACP 请求序号（递增复用）。
    QMap<int, PendingStart> m_pendingStarts;          ///< 按槽位保存待确认请求。
    QMap<int, PendingValidation> m_pendingValidations;///< 按槽位保存待综合校验请求。
    QMap<int, BacpRelayTestCodec> m_ackCodecs;        ///< 每个槽位独立维护拆包缓存。
};

#endif // RELAYTESTCOMMANDSERVICE_H
