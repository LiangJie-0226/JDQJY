/**
 * @file TaskMetricDialog.h
 * @brief 工位任务详情弹框：每轮一张卡片，线圈指标置顶、触点表格在下。
 *
 * 本弹框只读取业务层已经写入数据库的工程量结果，不接触BACP报文和原始
 * 字节流。弹窗以非模态方式常驻：任务执行期间每500 ms刷新最新计算值。
 * 单页按轮次展示——每轮一张卡片：卡片内上方为本轮线圈指标（名称+数值
 * 标签行），下方为该轮触点表（行=G1~G4，列=绑定的NC/NO接触电阻与时间
 * 指标）；每轮表格固定展开G1～G4且不启用表内滚动，多轮卡片由外层页面
 * 统一纵向滚动。
 */
#ifndef TASKMETRICDIALOG_H
#define TASKMETRICDIALOG_H

#include <QDialog>
#include <QHash>

#include "model/MeasureRecord.h"
#include "model/RelayTestProfile.h"

class QGroupBox;
class QHBoxLayout;
class QLabel;
class QTableWidget;
class QTimer;
class QVBoxLayout;

/** @brief 展示单个工位每轮线圈与触点指标的只读单页窗口。 */
class TaskMetricDialog final : public QDialog
{
    Q_OBJECT

public:
    /**
     * @brief 创建任务详情弹框。
     * @param slot 零基工位编号。
     * @param taskId 当前BACP任务号；0表示尚未启动任务。
     * @param subTaskId 当前任务数据库子任务ID；为空时仅展示配置指标。
     * @param profile 当前工位启动时冻结的指标和阈值快照。
     * @param running true表示任务仍在执行，弹框将周期刷新数据库结果。
     * @param parent 父窗口指针。
     */
    explicit TaskMetricDialog(int slot,
                              quint32 taskId,
                              const QString &subTaskId,
                              const RelayTestProfile &profile,
                              bool running,
                              QWidget *parent = nullptr);

    /**
     * @brief 任务执行中转发STATE_CHANGED事件，刷新顶部实时进度文本。
     * @param state MCU状态码（1～8执行中，9完成，10故障）。
     * @param stepOrder 当前执行的计划步骤号。
     * @param cycleIndex 当前循环轮次。
     * @param progressPermille 任务进度千分比。
     */
    void updateLiveState(quint8 state,
                         quint8 stepOrder,
                         quint16 cycleIndex,
                         quint16 progressPermille);

private:
    /** @brief 一张轮次卡片：线圈标签行 + 触点指标表。 */
    struct RoundCard
    {
        QGroupBox *card = nullptr;        ///< 卡片容器，标题为“第N轮”。
        QTableWidget *table = nullptr;    ///< 卡片内触点/时间指标表。
        QHBoxLayout *coilRow = nullptr;   ///< 卡片内线圈指标标签行。
        QList<QLabel *> coilLabels;       ///< 与绑定线圈规则一一对应的数值标签。
    };

    /** @brief 创建标题、轮次卡片容器和关闭按钮。 */
    void buildUi();

    /** @brief 从当前子任务重新读取指标记录并刷新各卡片内容。 */
    void reloadRecords();

    /** @brief 为新出现的轮次创建卡片；已有卡片按最新记录刷新内容。 */
    void refreshRoundCards();

    /** @brief 刷新一张卡片：线圈标签行 + 触点表（行=G1~G4）。 */
    void fillRoundCard(RoundCard &round, int cycle);

    /** @brief 在当前记录中查找指定指标位、轮次和通道的记录。 */
    const MeasureRecord *findRecord(int itemBit, int cycleNo,
                                    const QString &channel) const;

    /** @brief 返回记录中已出现的最大轮次号；无记录返回0。 */
    int maxCycleNo() const;

    int m_slot = -1;                    ///< 零基工位编号。
    quint32 m_taskId = 0U;              ///< BACP任务流水号。
    QString m_subTaskId;                ///< 指标记录所属数据库子任务ID。
    RelayTestProfile m_profile;         ///< 启动时冻结的指标阈值快照。
    bool m_running = false;             ///< 是否需要持续刷新执行中数据。
    QList<MeasureRecord> m_records;     ///< 最近一次读取的指标记录缓存。
    int m_lastRecordCount = -1;         ///< 上次刷新卡片时的记录数，用于增量刷新。

    QLabel *m_liveLabel = nullptr;       ///< 顶行右侧的实时进度文本。
    QVBoxLayout *m_roundLayout = nullptr; ///< 每轮卡片纵向容器。
    QHash<int, RoundCard> m_roundCards;   ///< 轮次号到卡片的映射。

    QTimer *m_refreshTimer = nullptr;    ///< 执行期间的数据库刷新定时器。
};

#endif // TASKMETRICDIALOG_H
