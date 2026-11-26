/** @file BacpBoardIdentityCodec.h @brief 板卡身份BACP编解码。作者 Liangjie；创建日期：2026-10-29。 */
#ifndef BACP_BOARD_IDENTITY_CODEC_H
#define BACP_BOARD_IDENTITY_CODEC_H
#include <QByteArray>
#include <QList>
#include <QVariantMap>

/** @class BacpBoardIdentityCodec @brief 不依赖网络和界面的有界流式编解码器。 */
class BacpBoardIdentityCodec final {
public:
    struct Frame {
        quint8 cmd = 0;
        quint8 flags = 0;
        quint8 seq = 0;
        QByteArray payload;
        quint8 channel = 0xff;
        quint8 protocolType = 0;
        quint8 workMode = 0;
        QByteArray parameters = QByteArray(8, '\0');
    };
    /** @brief 生成完整帧，负载超限时返回空。 */
    static QByteArray pack(const Frame &frame);
    /** @brief 输入任意拆包/粘包字节，返回通过长度和CRC校验的帧。 */
    QList<Frame> feed(const QByteArray &data);
    /** @brief 编码固定112字节身份，输入应事先通过字段校验。 */
    static QByteArray encodeIdentity(const QVariantMap &identity, quint16 status = 0);
    /** @brief 解析身份；格式、版本或字段非法返回false且清空输出。 */
    static bool decodeIdentity(const QByteArray &payload, QVariantMap &identity, quint16 &status);
    /** @brief 字段合法返回空，否则返回中文错误。 */
    static QString validateFields(const QString &sn, const QString &boardType,
                                  const QString &hardwareVersion, const QString &productionDate);
private:
    static quint16 crc16(const QByteArray &data);
    QByteArray m_buffer;
};
#endif
