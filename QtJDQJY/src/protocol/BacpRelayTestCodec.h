#ifndef BACPRELAYTESTCODEC_H
#define BACPRELAYTESTCODEC_H

#include <QByteArray>

/**
 * @brief BACP继电器测试命令编码器。
 *
 * 本类只负责把已经校验过的业务参数编码为线路字节，不访问界面、数据库
 * 或TCP套接字，从而保证协议细节不会进入UI层。
 */
class BacpRelayTestCodec final
{
public:
    /**
     * @brief 编码START_TEST(0x22)命令。
     * @param taskId 非零任务号。
     * @param configCrc32 配置快照CRC；老化联调阶段传0使用固件内置配置。
     * @param sequence BACP请求序号。
     * @return 完整BACP帧；taskId为0时返回空字节串。
     */
    static QByteArray buildStartTest(quint32 taskId,
                                     quint32 configCrc32,
                                     quint8 sequence);

private:
    /** @brief 计算与嵌入式bus_protocol_crc16一致的CRC-16/MODBUS。 */
    static quint16 crc16(const QByteArray &data);
};

#endif // BACPRELAYTESTCODEC_H
