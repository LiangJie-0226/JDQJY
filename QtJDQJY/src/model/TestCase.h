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
#include "ModelEnums.h"

/**
 * @brief 测试案例模型。
 *
 * 对应 test_case 表，保存 TCGL XML 案例的元数据与原始内容，
 * 全部为内联 setter/getter。
 */
class TestCase : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY(TestCase)
public:
    /** @brief 构造空测试案例对象。 */
    explicit TestCase(QObject *parent = nullptr) : QObject(parent) {}

    /** @brief 主键 ID，-1 表示未持久化。 */
    int id() const { return m_id; }
    void setId(int v) { m_id = v; }

    /** @brief 案例名称。 */
    const QString &name() const { return m_name; }
    void setName(const QString &v) { m_name = v; }

    /** @brief 案例版本号。 */
    const QString &version() const { return m_version; }
    void setVersion(const QString &v) { m_version = v; }

    /** @brief 案例描述。 */
    const QString &description() const { return m_description; }
    void setDescription(const QString &v) { m_description = v; }

    /** @brief 适用范围说明。 */
    const QString &scope() const { return m_scope; }
    void setScope(const QString &v) { m_scope = v; }

    /** @brief TCGL XML 文件相对路径（相对应用数据目录，如 testcases/xxx.xml）。 */
    const QString &xmlPath() const { return m_xmlPath; }
    void setXmlPath(const QString &v) { m_xmlPath = v; }

    /** @brief 来源 XML 文件名。 */
    const QString &fileName() const { return m_fileName; }
    void setFileName(const QString &v) { m_fileName = v; }

    /** @brief 启用状态：1=启用，0=禁用。 */
    int status() const { return m_status == RecordStatus::Active ? 1 : 0; }
    RecordStatus recordStatus() const { return m_status; }
    void setStatus(int v) { m_status = v != 0 ? RecordStatus::Active : RecordStatus::Inactive; }
    void setRecordStatus(RecordStatus v) { m_status = v; }

    /** @brief 创建时间。 */
    QDateTime createdAt() const { return m_createdAt; }
    void setCreatedAt(const QDateTime &v) { m_createdAt = v; }

    /** @brief 最后更新时间。 */
    QDateTime updatedAt() const { return m_updatedAt; }
    void setUpdatedAt(const QDateTime &v) { m_updatedAt = v; }

private:
    int m_id = -1;                          ///< 主键 ID，-1 表示未持久化
    QString m_name;                         ///< 案例名称
    QString m_version = QStringLiteral("1.0"); ///< 案例版本号
    QString m_description;                  ///< 案例描述
    QString m_scope;                        ///< 适用范围说明
    QString m_xmlPath;                      ///< TCGL XML 文件相对路径
    QString m_fileName;                     ///< 来源 XML 文件名
    RecordStatus m_status = RecordStatus::Active; ///< 启用状态。
    QDateTime m_createdAt;                  ///< 创建时间
    QDateTime m_updatedAt;                  ///< 最后更新时间
};

#endif // TESTCASE_H
