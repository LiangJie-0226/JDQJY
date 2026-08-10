#ifndef RELAYTESTCOMMANDSERVICE_H
#define RELAYTESTCOMMANDSERVICE_H

#include <QObject>

class DeviceConnectionService;

/**
 * @brief 继电器测试命令服务。
 *
 * 该服务把UI的高层“启动老化任务”意图转换为BACP命令，并通过连接服务
 * 发送；UI无需接触命令码、字节序、CRC或线路帧。
 */
class RelayTestCommandService final : public QObject
{
    Q_OBJECT
public:
    explicit RelayTestCommandService(DeviceConnectionService *connection,
                                     QObject *parent = nullptr);

    /**
     * @brief 向指定嵌入式槽位发送老化联调开始命令。
     * @param slot 零基设备槽位。
     * @param taskId 非零任务号。
     * @param errorText 失败时返回可显示的中文原因，可为空。
     * @return 成功写入TCP发送缓冲区返回true。
     */
    bool startAgingTest(int slot, quint32 taskId, QString *errorText = nullptr);

private:
    DeviceConnectionService *m_connection = nullptr;
    quint8 m_sequence = 0U;
};

#endif // RELAYTESTCOMMANDSERVICE_H
