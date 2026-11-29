/** @file ArchiveService.h @brief 完整批次归档副本的生成、校验和只读访问。 */
#ifndef ARCHIVESERVICE_H
#define ARCHIVESERVICE_H

#include <QString>
#include <QStringList>
#include <QList>
#include "service/TaskMetricService.h"

/** @brief 已封存归档的清单信息。 */
struct ArchiveInfo
{
    QString batchId;
    QStringList subTaskIds;
    qint64 recordCount = 0;
};

/** @class ArchiveService @brief 创建独立归档副本，保留主库完整数据。 */
class ArchiveService final
{
public:
    /**
     * @brief 将一个已结束批次复制到独立SQLite文件，可在工作线程调用。
     * @param sourcePath 主库路径，仅以只读方式连接。
     * @param batchId 完整批次编号。
     * @param destination 新归档文件路径，同批次重复调用会校验已有文件。
     * @param error 输出错误说明。
     * @return 已生成并校验成功返回true，否则返回false。
     */
    static bool create(const QString &sourcePath, const QString &batchId,
                       const QString &destination, QString *error);
    /** @brief 校验归档版本、清单、外键和完整性；成功返回true。 */
    static bool verify(const QString &path, ArchiveInfo *info, QString *error);
    /**
     * @brief 读取归档前使用的校验入口。
     *
     * 文件大小和修改时间与本进程内上次完整校验时相同，则复用那次结果，
     * 不再重复扫描整个文件；其余情况与 verify 相同。
     */
    static bool verifyForRead(const QString &path, ArchiveInfo *info, QString *error);
    /** @brief 只读加载归档中的报告快照；失败时保留调用方快照。 */
    static bool load(const QString &path, const QString &subTaskId,
                     TaskMetricSnapshot *snapshot, QString *error);
    /** @brief 校验并登记归档位置，在同一主库事务中清理对应批次明细。 */
    static bool relocate(const QString &sourcePath, const QString &batchId,
                         const QString &archivePath, QString *error);
    /** @brief 根据报告目录定位归档，空路径表示主库；文件异常时返回false。 */
    static bool resolve(const QString &subTaskId, QString *archivePath, QString *error,
                        Database *source = nullptr);
    /** @brief 查询批次登记位置，供列表展示；不进行文件校验。 */
    static QString registeredPath(const QString &batchId);
    /** @brief 原归档移动后更新路径，要求文件摘要与登记值一致。 */
    static bool relink(const QString &batchId, const QString &path, QString *error,
                       Database *source = nullptr);
    /** @brief 空闲时按保留天数选择一个未归档批次；空串表示无候选。 */
    static QString nextCandidate(int retainDays, QString *error);
    /** @brief 复制封存归档并验证SHA-256，已有相同备份可重复执行。 */
    static bool backup(const QString &source, const QString &destination, QString *error);
};
#endif
