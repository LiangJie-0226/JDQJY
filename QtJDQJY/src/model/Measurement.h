/**
 * @file Measurement.h
 * @brief 单次测量数据模型头文件
 *
 * 封装继电器某通道某测试项的测量结果，
 * 包含测量值、单位、判定结果及原始数据块。
 */
#ifndef MEASUREMENT_H
#define MEASUREMENT_H

#include <QObject>
#include <QByteArray>

/**
 * @class Measurement
 * @brief 单条测量记录模型
 *
 * 与数据库结果表对应，存储一次具体测试的量化数据
 * 及合格判定信息。
 */
class Measurement : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int id READ id WRITE setId NOTIFY idChanged)
    Q_PROPERTY(int resultId READ resultId WRITE setResultId NOTIFY resultIdChanged)
    Q_PROPERTY(int channel READ channel WRITE setChannel NOTIFY channelChanged)
    Q_PROPERTY(int itemType READ itemType WRITE setItemType NOTIFY itemTypeChanged)
    Q_PROPERTY(double value READ value WRITE setValue NOTIFY valueChanged)
    Q_PROPERTY(QString unit READ unit WRITE setUnit NOTIFY unitChanged)
    Q_PROPERTY(bool judged READ judged WRITE setJudged NOTIFY judgedChanged)
    Q_PROPERTY(bool pass READ pass WRITE setPass NOTIFY passChanged)
    Q_PROPERTY(QByteArray rawBlob READ rawBlob WRITE setRawBlob NOTIFY rawBlobChanged)

public:
    /**
     * @brief 构造 Measurement 实例
     * @param parent 父对象指针，默认为 nullptr
     */
    explicit Measurement(QObject *parent = nullptr);

    /* ---------- 记录 ID ---------- */
    int id() const { return m_id; }
    void setId(int v) { if (m_id != v) { m_id = v; emit idChanged(); } }

    /* ---------- 所属结果 ID ---------- */
    int resultId() const { return m_resultId; }
    void setResultId(int v) { if (m_resultId != v) { m_resultId = v; emit resultIdChanged(); } }

    /* ---------- 通道号 ---------- */
    int channel() const { return m_channel; }
    void setChannel(int v) { if (m_channel != v) { m_channel = v; emit channelChanged(); } }

    /* ---------- 测试项类型 ---------- */
    int itemType() const { return m_itemType; }
    void setItemType(int v) { if (m_itemType != v) { m_itemType = v; emit itemTypeChanged(); } }

    /* ---------- 测量值 ---------- */
    double value() const { return m_value; }
    void setValue(double v) { if (!qFuzzyCompare(m_value, v)) { m_value = v; emit valueChanged(); } }

    /* ---------- 计量单位 ---------- */
    QString unit() const { return m_unit; }
    void setUnit(const QString &v) { if (m_unit != v) { m_unit = v; emit unitChanged(); } }

    /* ---------- 是否已判定 ---------- */
    bool judged() const { return m_judged; }
    void setJudged(bool v) { if (m_judged != v) { m_judged = v; emit judgedChanged(); } }

    /* ---------- 判定结果（合格/不合格） ---------- */
    bool pass() const { return m_pass; }
    void setPass(bool v) { if (m_pass != v) { m_pass = v; emit passChanged(); } }

    /* ---------- 原始二进制数据 ---------- */
    QByteArray rawBlob() const { return m_rawBlob; }
    void setRawBlob(const QByteArray &v) { if (m_rawBlob != v) { m_rawBlob = v; emit rawBlobChanged(); } }

signals:
    void idChanged();
    void resultIdChanged();
    void channelChanged();
    void itemTypeChanged();
    void valueChanged();
    void unitChanged();
    void judgedChanged();
    void passChanged();
    void rawBlobChanged();

private:
    int m_id = -1;          ///< 测量记录唯一标识，默认 -1 表示未持久化
    int m_resultId = -1;    ///< 关联的 TestResult ID
    int m_channel = 0;      ///< 继电器通道编号
    int m_itemType = 0;     ///< 测试项类型枚举值
    double m_value = 0.0;   ///< 测量数值
    QString m_unit;         ///< 数值单位（如 V、A、Ω、ms）
    bool m_judged = false;  ///< 是否已完成合格判定
    bool m_pass = false;    ///< 判定结果：true 合格，false 不合格
    QByteArray m_rawBlob;   ///< 设备上报的原始字节流，用于追溯
};

#endif // MEASUREMENT_H
