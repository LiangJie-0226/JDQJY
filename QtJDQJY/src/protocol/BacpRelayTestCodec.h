/**
 * @file BacpRelayTestCodec.h
 * @brief BACP继电器测试编解码器——配置、开始命令、应答及指标结果。
 */
#ifndef BACPRELAYTESTCODEC_H
#define BACPRELAYTESTCODEC_H

#include <QByteArray>
#include <QList>

/**
 * @brief BACP继电器测试命令编码器。
 *
 * 本类只负责把已经校验过的业务参数编码为线路字节，不访问界面、数据库
 * 或TCP套接字，从而保证协议细节不会进入UI层。
 */
class BacpRelayTestCodec final
{
public:
    /** @brief 一条不依赖Qt业务模型的线路指标规则。 */
    struct MetricRule
    {
        quint8 itemBit = 0U;
        quint8 channel = 0U;
        quint8 flags = 0U;
        quint8 unit = 0U;
        qint32 minimum = 0;
        qint32 maximum = 0;
        quint32 linkId = 0U;
    };

    /** @brief SET_TEST_CONFIG固定头及其指标规则。 */
    struct TestConfig
    {
        quint32 taskId = 0U;
        quint8 testMode = 0U;
        quint8 contactGroups = 0U;
        quint32 templateId = 0U;
        quint32 testCaseId = 0U;
        quint16 enabledMetricMask = 0U;
        quint16 requiredMetricMask = 0U;
        qint32 startVoltageMv = 0;
        qint32 maxVoltageMv = 0;
        qint32 stepVoltageMv = 0;
        qint32 ratedVoltageMv = 0;
        qint32 currentLimitUa = 0;
        quint32 stableTimeMs = 0U;
        quint32 cycleDelayMs = 0U;   ///< 老化轮询间隔（ms）；0表示MCU使用500ms缺省
        quint32 energizeTimeMs = 0U;
        quint32 deenergizeTimeMs = 0U;
        quint32 actionTimeoutMs = 0U;
        quint16 cycleCount = 1U;
        QList<MetricRule> metrics;
    };

    /** @brief MCU对一条START_TEST命令的即时投递应答。 */
    struct StartTestAck
    {
        quint32 taskId = 0U;    ///< 原请求任务号。
        quint8 testMode = 0U;   ///< 原请求测试模式1..3。
        quint8 result = 0xFFU;  ///< 0接受、1重复幂等、2..6拒绝原因。
        quint8 sequence = 0U;   ///< 原请求BACP序号。

        /** @brief 接受和重复幂等均表示MCU已经持有该任务。 */
        bool accepted() const { return result <= 1U; }
    };

    /** @brief MCU对配置、计划和硬件能力综合校验的应答。 */
    struct ValidationAck
    {
        quint32 taskId = 0U;
        quint32 configCrc32 = 0U;
        quint8 result = 0xFFU;   ///< 0通过，非0表示errorCode对应的失败。
        quint8 state = 0U;
        quint16 errorCode = 0U;
        quint32 detail = 0U;
        quint8 sequence = 0U;

        /** @brief 返回综合校验是否通过。 */
        bool accepted() const { return result == 0U; }
    };

    /** @brief MCU异步上报的一项测量、有效性及判定结果。 */
    struct MetricResult
    {
        quint32 taskId = 0U;
        quint16 cycleIndex = 0U;
        quint8 stepOrder = 0U;
        quint8 itemBit = 0U;
        quint8 channel = 0U;
        quint8 unit = 0U;
        quint8 valid = 0U;
        quint8 result = 0U;
        qint32 value = 0;
        quint32 timestampUs = 0U;
        quint32 faultFlags = 0U;
    };

    /** @brief MCU 异步上报的试验状态事件。 */
    struct StateChanged
    {
        quint32 taskId = 0U;
        quint8 state = 0U;
        quint8 stepOrder = 0U;
        quint16 cycleIndex = 0U;
        quint16 progressPermille = 0U;
        quint8 result = 0U;
        quint8 reserved = 0U;
        quint32 timestampUs = 0U;
    };

    /** @brief MCU 上报的最终结论。 */
    struct TestFinished
    {
        quint32 taskId = 0U;
        quint8 result = 0U;
        quint8 finalState = 0U;
        quint16 completedCycles = 0U;
        quint16 passMetricMask = 0U;
        quint16 failMetricMask = 0U;
        quint16 faultCode = 0U;
        quint16 reserved = 0U;
    };

    /** @brief MCU 请求 Qt 设置程控电源。 */
    struct PowerRequest
    {
        quint32 taskId = 0U;
        quint32 requestId = 0U;
        qint32 targetVoltageMv = 0;
        quint32 timeoutMs = 0U;
    };

    /** @brief MCU 上报保护或流程故障。 */
    struct FaultEvent
    {
        quint32 taskId = 0U;
        quint16 faultCode = 0U;
        quint8 state = 0U;
        quint8 stepOrder = 0U;
        quint32 detail = 0U;
        quint16 cycleIndex = 0U;
        quint8 severity = 0U;
        quint8 reserved = 0U;
    };

    /** @brief 一次TCP输入中解析到的全部业务帧。 */
    struct DecodedFrames
    {
        QList<StartTestAck> acknowledgements;
        QList<ValidationAck> validationAcks;
        QList<MetricResult> metricResults;
        QList<StateChanged> stateChanges;
        QList<TestFinished> testFinished;
        QList<PowerRequest> powerRequests;
        QList<FaultEvent> faultEvents;
    };

    /** @brief 编码完整SET_TEST_CONFIG帧并返回业务配置CRC32。 */
    static QByteArray buildTestConfig(const TestConfig &config,
                                      quint8 sequence,
                                      quint32 *configCrc32);

    /**
     * @brief 编码START_TEST(0x22)命令。
     * @param taskId 非零任务号。
     * @param testMode 测试模式：1=步进升压/降压，2=额定电压综合，3=老化。
     * @param configCrc32 配置快照CRC；当前三模式联调阶段传0使用固件内置配置。
     * @param sequence BACP请求序号。
     * @return 完整BACP帧；taskId为0时返回空字节串。
     */
    static QByteArray buildStartTest(quint32 taskId,
                                     quint8 testMode,
                                     quint32 configCrc32,
                                     quint8 sequence);

    /** @brief 编码 POWER_APPLIED(0x25) 帧，20 字节负载。 */
    static QByteArray buildPowerApplied(quint32 taskId,
                                        quint32 requestId,
                                        qint32 targetVoltageMv,
                                        qint32 actualVoltageMv,
                                        quint8 applied,
                                        quint8 sequence);

    /**
     * @brief 编码 STEP_SEQUENCE_END(0x27) 帧，12 字节负载。
     *
     * 模式1步进扫描由Qt主控：扫描（升压全程+末点单跳0V）完成后发送本帧，
     * 通知固件退出PH13捕获循环并进入指标发布收尾。
     * @param taskId 非零任务号。
     * @param flags 结束标志位；bit0=异常中止（预留）。
     * @param lastActualMv 扫描末点电源实测电压（mV），仅供固件日志。
     * @param sequence BACP请求序号。
     * @return 完整BACP帧；taskId为0时返回空字节串。
     */
    static QByteArray buildStepSequenceEnd(quint32 taskId,
                                           quint8 flags,
                                           qint32 lastActualMv,
                                           quint8 sequence);

    /** @brief 编码 VALIDATE_CONFIG(0x21) 帧，8 字节负载。 */
    static QByteArray buildValidateConfig(quint32 taskId,
                                          quint32 configCrc32,
                                          quint8 sequence);

    /** @brief 编码 STOP_TEST(0x23) 帧，8 字节负载。 */
    static QByteArray buildStopTest(quint32 taskId,
                                    quint8 reason,
                                    quint8 sequence);

    /** @brief 编码 GET_TEST_STATUS(0x24) 帧，4 字节负载。 */
    static QByteArray buildGetTestStatus(quint32 taskId,
                                         quint8 sequence);

    /** @brief 清空当前TCP会话尚未组成完整帧的尾部缓存。 */
    void reset();

    /**
     * @brief 从任意TCP字节块中流式提取START_TEST_ACK和METRIC_RESULT帧。
     * @param data 可包含拆包、粘包或其他BACP命令的原始字节。
     * @return 本次解析出的全部合法开始应答和指标结果。
     */
    DecodedFrames process(const QByteArray &data);

private:
    /** @brief 计算与嵌入式bus_protocol_crc16一致的CRC-16/MODBUS。 */
    static quint16 crc16(const QByteArray &data);
    /** @brief 计算配置快照CRC-32/ISO-HDLC。 */
    static quint32 crc32(const QByteArray &data);

    QByteArray m_receiveBuffer; ///< 尚未组成完整BACP帧的TCP尾部字节。
};

#endif // BACPRELAYTESTCODEC_H
