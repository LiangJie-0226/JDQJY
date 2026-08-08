/**
 * @file TestSession.h
 * @brief 测试会话数据模型头文件
 *
 * 封装一次完整测试会话的元数据，包括被测器件信息、
 * 测试时间、环境条件及总体判定结果。
 */
#ifndef TESTSESSION_H
#define TESTSESSION_H

#include <QObject>
#include <QDateTime>
#include <QString>
#include <QVariantList>

/**
 * @class TestSession
 * @brief 继电器测试会话模型
 *
 * 对应数据库中的 test_session 表，记录一次测试任务的
 * 起止时间、操作员、DUT 信息、环境温湿度及综合结果。
 */
class TestSession : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int id READ id WRITE setId NOTIFY idChanged)
    Q_PROPERTY(int deviceId READ deviceId WRITE setDeviceId NOTIFY deviceIdChanged)
    Q_PROPERTY(int templateId READ templateId WRITE setTemplateId NOTIFY templateIdChanged)
    Q_PROPERTY(int operatorId READ operatorId WRITE setOperatorId NOTIFY operatorIdChanged)
    Q_PROPERTY(QString dutSn READ dutSn WRITE setDutSn NOTIFY dutSnChanged)
    Q_PROPERTY(QString dutLot READ dutLot WRITE setDutLot NOTIFY dutLotChanged)
    Q_PROPERTY(QDateTime startedAt READ startedAt WRITE setStartedAt NOTIFY startedAtChanged)
    Q_PROPERTY(QDateTime finishedAt READ finishedAt WRITE setFinishedAt NOTIFY finishedAtChanged)
    Q_PROPERTY(QString overallResult READ overallResult WRITE setOverallResult NOTIFY overallResultChanged)
    Q_PROPERTY(double ambientTemp READ ambientTemp WRITE setAmbientTemp NOTIFY ambientTempChanged)
    Q_PROPERTY(double ambientHumidity READ ambientHumidity WRITE setAmbientHumidity NOTIFY ambientHumidityChanged)
    Q_PROPERTY(QString notes READ notes WRITE setNotes NOTIFY notesChanged)

public:
    /**
     * @brief 构造 TestSession 实例
     * @param parent 父对象指针，默认为 nullptr
     */
    explicit TestSession(QObject *parent = nullptr);

    /* ---------- 会话 ID ---------- */
    int id() const { return m_id; }
    void setId(int v) { if (m_id != v) { m_id = v; emit idChanged(); } }

    /* ---------- 关联设备 ID ---------- */
    int deviceId() const { return m_deviceId; }
    void setDeviceId(int v) { if (m_deviceId != v) { m_deviceId = v; emit deviceIdChanged(); } }

    /* ---------- 关联模板 ID ---------- */
    int templateId() const { return m_templateId; }
    void setTemplateId(int v) { if (m_templateId != v) { m_templateId = v; emit templateIdChanged(); } }

    /* ---------- 操作员 ID ---------- */
    int operatorId() const { return m_operatorId; }
    void setOperatorId(int v) { if (m_operatorId != v) { m_operatorId = v; emit operatorIdChanged(); } }

    /* ---------- 被测器件序列号 ---------- */
    QString dutSn() const { return m_dutSn; }
    void setDutSn(const QString &v) { if (m_dutSn != v) { m_dutSn = v; emit dutSnChanged(); } }

    /* ---------- 被测器件批次号 ---------- */
    QString dutLot() const { return m_dutLot; }
    void setDutLot(const QString &v) { if (m_dutLot != v) { m_dutLot = v; emit dutLotChanged(); } }

    /* ---------- 测试开始时间 ---------- */
    QDateTime startedAt() const { return m_startedAt; }
    void setStartedAt(const QDateTime &v) { if (m_startedAt != v) { m_startedAt = v; emit startedAtChanged(); } }

    /* ---------- 测试结束时间 ---------- */
    QDateTime finishedAt() const { return m_finishedAt; }
    void setFinishedAt(const QDateTime &v) { if (m_finishedAt != v) { m_finishedAt = v; emit finishedAtChanged(); } }

    /* ---------- 综合判定结果 ---------- */
    QString overallResult() const { return m_overallResult; }
    void setOverallResult(const QString &v) { if (m_overallResult != v) { m_overallResult = v; emit overallResultChanged(); } }

    /* ---------- 环境温度（°C） ---------- */
    double ambientTemp() const { return m_ambientTemp; }
    void setAmbientTemp(double v) { if (!qFuzzyCompare(m_ambientTemp, v)) { m_ambientTemp = v; emit ambientTempChanged(); } }

    /* ---------- 环境湿度（%RH） ---------- */
    double ambientHumidity() const { return m_ambientHumidity; }
    void setAmbientHumidity(double v) { if (!qFuzzyCompare(m_ambientHumidity, v)) { m_ambientHumidity = v; emit ambientHumidityChanged(); } }

    /* ---------- 备注 ---------- */
    QString notes() const { return m_notes; }
    void setNotes(const QString &v) { if (m_notes != v) { m_notes = v; emit notesChanged(); } }

signals:
    void idChanged();
    void deviceIdChanged();
    void templateIdChanged();
    void operatorIdChanged();
    void dutSnChanged();
    void dutLotChanged();
    void startedAtChanged();
    void finishedAtChanged();
    void overallResultChanged();
    void ambientTempChanged();
    void ambientHumidityChanged();
    void notesChanged();

private:
    int m_id = -1;              ///< 会话唯一标识，默认 -1 表示未持久化
    int m_deviceId = -1;        ///< 关联测试设备 ID
    int m_templateId = -1;      ///< 关联测试模板 ID
    int m_operatorId = -1;      ///< 执行测试的操作员 ID
    QString m_dutSn;            ///< 被测器件（DUT）序列号
    QString m_dutLot;           ///< 被测器件生产批次号
    QDateTime m_startedAt;      ///< 测试开始时间戳
    QDateTime m_finishedAt;     ///< 测试结束时间戳
    QString m_overallResult;    ///< 综合判定结果（如 PASS / FAIL / PENDING）
    double m_ambientTemp = 0.0; ///< 环境温度，单位摄氏度
    double m_ambientHumidity = 0.0; ///< 环境湿度，单位 %RH
    QString m_notes;            ///< 附加备注信息
};

#endif // TESTSESSION_H
