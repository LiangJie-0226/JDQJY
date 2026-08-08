/**
 * @file TestCase.h
 * @brief 测试案例模型（POD 业务模型）。
 *
 * 对应 test_case 表，承载 TCGL XML 案例的元数据与原始内容。
 */
#ifndef TESTCASE_H
#define TESTCASE_H

#include <QObject>
#include <QDateTime>

class TestCase : public QObject
{
    Q_OBJECT
public:
    explicit TestCase(QObject *parent = nullptr) : QObject(parent) {}

    int id() const { return m_id; }
    void setId(int v) { m_id = v; }

    QString name() const { return m_name; }
    void setName(const QString &v) { m_name = v; }

    QString version() const { return m_version; }
    void setVersion(const QString &v) { m_version = v; }

    QString description() const { return m_description; }
    void setDescription(const QString &v) { m_description = v; }

    QString scope() const { return m_scope; }
    void setScope(const QString &v) { m_scope = v; }

    QString xmlContent() const { return m_xmlContent; }
    void setXmlContent(const QString &v) { m_xmlContent = v; }

    QString fileName() const { return m_fileName; }
    void setFileName(const QString &v) { m_fileName = v; }

    int status() const { return m_status; }
    void setStatus(int v) { m_status = v; }

    QDateTime createdAt() const { return m_createdAt; }
    void setCreatedAt(const QDateTime &v) { m_createdAt = v; }

    QDateTime updatedAt() const { return m_updatedAt; }
    void setUpdatedAt(const QDateTime &v) { m_updatedAt = v; }

private:
    int m_id = -1;
    QString m_name;
    QString m_version = QStringLiteral("1.0");
    QString m_description;
    QString m_scope;
    QString m_xmlContent;
    QString m_fileName;
    int m_status = 1;               ///< 1=启用，0=禁用
    QDateTime m_createdAt;
    QDateTime m_updatedAt;
};

#endif // TESTCASE_H
