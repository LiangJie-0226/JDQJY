#include "RelayTestCommandService.h"

#include "comm/DeviceConnectionService.h"
#include "protocol/BacpRelayTestCodec.h"

RelayTestCommandService::RelayTestCommandService(DeviceConnectionService *connection,
                                                 QObject *parent)
    : QObject(parent),
      m_connection(connection)
{
}

bool RelayTestCommandService::startAgingTest(int slot,
                                             quint32 taskId,
                                             QString *errorText)
{
    if (m_connection == nullptr || !m_connection->isConnected(slot)) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("当前工位的嵌入式客户端未连接");
        return false;
    }

    const QByteArray frame = BacpRelayTestCodec::buildStartTest(
        taskId, 0U, ++m_sequence);
    if (frame.isEmpty() || !m_connection->sendRawData(slot, frame)) {
        if (errorText != nullptr)
            *errorText = QStringLiteral("开始任务命令未能写入TCP连接");
        return false;
    }
    return true;
}
