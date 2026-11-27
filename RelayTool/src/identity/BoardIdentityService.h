/** @file BoardIdentityService.h @brief 手动监听与板卡身份事务服务。作者 Liangjie；创建日期：2026-10-29。 */
#ifndef BOARD_IDENTITY_SERVICE_H
#define BOARD_IDENTITY_SERVICE_H
#include "BacpBoardIdentityCodec.h"
#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QMap>
#include <QSerialPort>

/** @class BoardIdentityService @brief 按连接隔离身份事务，不依赖重复的板卡槽位号。 */
class BoardIdentityService final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool listening READ listening NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QVariantList peers READ peers NOTIFY changed)
    Q_PROPERTY(int selectedPeer READ selectedPeer WRITE setSelectedPeer NOTIFY changed)
    Q_PROPERTY(QVariantMap identity READ identity NOTIFY changed)
    Q_PROPERTY(bool readValid READ readValid NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool serialOpen READ serialOpen NOTIFY changed)
    Q_PROPERTY(QStringList serialPorts READ serialPorts NOTIFY changed)
public:
    explicit BoardIdentityService(QObject *parent=nullptr);
    ~BoardIdentityService() override;
    bool listening() const { return m_server.isListening(); }
    QString status() const { return m_status; }
    QVariantList peers() const;
    int selectedPeer() const { return m_selected; }
    void setSelectedPeer(int id);
    QVariantMap identity() const { return m_identity; }
    bool readValid() const { return m_readValid; }
    bool busy() const { return m_phase != Idle; }
    bool serialOpen() const { return m_serial.isOpen(); }
    QStringList serialPorts() const;
    Q_INVOKABLE void openSerial(const QString &port);
    Q_INVOKABLE void closeSerial();
    Q_INVOKABLE void readNetwork();
    Q_INVOKABLE void writeNetwork(const QString &mac, const QString &ipv4,
                                  const QString &netmask, const QString &gateway, int boardId);
    /** @brief 手动绑定端口，失败通过状态和错误信号报告。 */
    Q_INVOKABLE void startListening(int port=6000);
    /** @brief 释放监听和会话，待完成写操作结果视为未知。 */
    Q_INVOKABLE void stopListening();
    /** @brief 查询选中连接的当前固化记录。 */
    Q_INVOKABLE void readIdentity();
    /** @brief 基于已读修订号提交身份，成功后自动回读核对。 */
    Q_INVOKABLE void writeIdentity(const QString &sn,const QString &boardType,
                                   const QString &hardwareVersion,const QString &productionDate);
signals:
    void changed();
    void identityRead();
    void errorOccurred(const QString &message);
private:
    enum Phase { Idle, Reading, Writing, Verifying };
    struct Peer { QTcpSocket *socket=nullptr; BacpBoardIdentityCodec codec; int boardId=0; };
    void acceptConnections();
    void receive(int id);
    void handle(int id,const BacpBoardIdentityCodec::Frame &frame);
    void request(quint8 command,Phase phase,const QByteArray &payload={});
    void fail(const QString &message);
    void invalidate();
    void handleNetwork(const BacpBoardIdentityCodec::Frame &frame);
    QSerialPort m_serial;
    BacpBoardIdentityCodec m_serialCodec;
    QTcpServer m_server;
    QTimer m_timeout;
    QMap<int,Peer> m_peers;
    int m_nextPeer=1;
    int m_selected=-1;
    int m_pendingPeer=-1;
    quint8 m_sequence=0;
    quint8 m_pendingSequence=0;
    quint8 m_pendingCommand=0;
    quint64 m_transactionToken=0;
    QByteArray m_pendingToken;
    Phase m_phase=Idle;
    QVariantMap m_identity;
    QVariantMap m_expected;
    bool m_readValid=false;
    QString m_status=QStringLiteral("尚未连接板卡");
};
#endif
