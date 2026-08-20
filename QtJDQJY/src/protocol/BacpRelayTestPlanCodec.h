/**
 * @file BacpRelayTestPlanCodec.h
 * @brief 将白名单RelayWorkflow编译为SET_TEST_PLAN线路帧。
 */
#ifndef BACPRELAYTESTPLANCODEC_H
#define BACPRELAYTESTPLANCODEC_H

#include <QByteArray>
#include <QString>

#include "model/RelayTestProfile.h"

/** @class BacpRelayTestPlanCodec @brief 纯协议计划编译器，不访问UI、数据库或网络。 */
class BacpRelayTestPlanCodec final
{
public:
    /**
     * @brief 编译并封装SET_TEST_PLAN命令。
     * @param taskId 与配置快照一致的非零任务号。
     * @param profile 已通过XML白名单校验的任务快照。
     * @param sequence BACP帧序号。
     * @param planCrc32 成功时返回计划头和步骤区的CRC32，可为空。
     * @param errorText 失败时返回可读原因，可为空。
     * @return 成功返回完整BACP帧；失败返回空字节串。
     */
    static QByteArray buildSetTestPlan(quint32 taskId,
                                       const RelayTestProfile &profile,
                                       quint8 sequence,
                                       quint32 *planCrc32 = nullptr,
                                       QString *errorText = nullptr);

private:
    BacpRelayTestPlanCodec() = delete;
};

#endif // BACPRELAYTESTPLANCODEC_H
