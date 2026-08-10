#ifndef TASKEXECUTEVIEW_H
#define TASKEXECUTEVIEW_H

#include <QWidget>
#include <QVector>
#include <QMap>
#include <QString>

#include "model/RelayTestProfile.h"
#include "model/TestPlan.h"
#include "model/SubTask.h"
#include "model/MeasureRecord.h"

class QLabel;
class QPushButton;
class QGridLayout;
class QTimer;
class RelayWorkstationCard;
class RelayTestProfileService;
class SubTaskRepo;
class MeasureRecordRepo;

/**
 * @file TaskExecuteView.h
 * @brief UIv3实验工作台视图。
 *
 * 页面采用8个继电器工位卡片：初始仅1个工位显示识别结果，其余工位
 * 显示“未识别”。校验和任务执行过程统一显示在卡片顶部，不使用弹窗，
 * 卡片底部也不显示额外状态栏。
 *
 * 本类只管理界面状态。扫码解析、继电器型号匹配和BACP报文处理应位于
 * 业务层或通信层，完成后调用 setPlan() 或后续扫码结果接口更新页面。
 */
class TaskExecuteView : public QWidget
{
    Q_OBJECT
public:
    /**
     * @brief 构造实验工作台视图。
     * @param profileService 型号/案例/指标配置服务（不接管所有权）
     * @param parent 父窗口指针
     */
    explicit TaskExecuteView(RelayTestProfileService *profileService,
                             QWidget *parent = nullptr);

    /** @brief 设置当前测试计划并更新第一个已识别工位。 */
    void setPlan(const TestPlan &plan);

    /** @brief 返回当前测试计划。 */
    const TestPlan &plan() const { return m_plan; }

    /** @brief 返回当前数据库选择解析出的完整任务配置快照。 */
    const RelayTestProfile &currentProfile() const { return m_profile; }

    /** @brief 返回当前选中工位（0基槽位）。 */
    int currentSlot() const { return m_currentSlot; }

public slots:
    /** @brief 重新读取数据库型号、案例关联和指标配置。 */
    void reloadCatalog();

signals:
    /** @brief 保留原有创建任务请求，供主窗口兼容使用。 */
    void createTaskRequested();

    /** @brief 校验通过后请求业务层启动测试。 */
    void startExecutionRequested();

    /** @brief 保留原有导出结果请求，供主窗口兼容使用。 */
    void exportResultsRequested();

public slots:
    /** @brief 根据测试控制器状态码更新当前卡片顶部执行过程。 */
    void onTestStateChanged(int state);

    /**
     * @brief 接收某槽位测量结果并落库（measure_record 含 slot）。
     * @param slot    槽位（0基，对应板卡ID-1）
     * @param channel 通道号
     * @param itemType 指标类型
     * @param value   实测值
     * @param unit    单位
     */
    void onMeasurement(int slot, int channel, int itemType, double value, const QString &unit);

    /** @brief 第 slot 路测试开始：建立 sub_task 记录（含 slot）并切换卡片状态。 */
    void onTestStarted(int slot);

    /** @brief 第 slot 路测试结束：更新 sub_task 结论并写入落库。 */
    void onTestFinished(int slot, bool overallPass);

    /** @brief 第 slot 路嵌入式设备连接状态变化，按槽位更新对应卡片。 */
    void onConnectionStateChanged(int slot, bool connected);

private:
    /** @brief 构建工作台整体布局。 */
    void buildUi();

    /** @brief 创建8张工位卡片并建立卡片信号连接。 */
    void buildCards();

    /** @brief 根据单台/8工位模式重新排列卡片。 */
    void rebuildCardGrid();

    /** @brief 选中指定的已识别工位。 */
    void selectSlot(int slotIndex);

    /** @brief 开始500ms间隔的自动校验过程。 */
    void startValidation();

    /** @brief 推进一项自动校验。 */
    void advanceValidation();

    /** @brief 取消校验并恢复待校验状态。 */
    void cancelValidation();

    /** @brief 清除当前工位已有校验结果。 */
    void invalidateValidation();

    /** @brief 将指定数据库型号写入当前卡片并加载其关联案例。 */
    void applyModelOption(const RelayModelOption &option);

    /** @brief 解析当前型号和案例，生成任务配置快照。 */
    bool resolveCurrentSelection();

    /** @brief 根据当前方案生成执行步骤名称。 */
    QString executionStepText(int state) const;

    /** @brief 更新标题栏当前继电器摘要。 */
    void refreshCurrentRelaySummary();

    TestPlan m_plan;                    ///< 当前测试计划
    RelayTestProfileService *m_profileService = nullptr; ///< 数据库任务配置服务
    QList<RelayModelOption> m_catalog;  ///< 当前启用型号及关联案例目录
    RelayTestProfile m_profile;         ///< 当前任务配置快照
    QVector<RelayWorkstationCard *> m_cards; ///< 8个工位卡片
    int m_currentSlot = 0;              ///< 当前选中工位
    int m_validationIndex = 0;          ///< 当前校验步骤索引
    bool m_singleMode = false;          ///< 是否为单台铺满模式
    bool m_validated = false;           ///< 当前工位是否已经校验通过
    bool m_running = false;             ///< 当前工位是否正在执行
    bool m_deviceConnected = false;     ///< 当前选中槽位的嵌入式设备连接状态
    QVector<bool> m_slotConnected = QVector<bool>(8, false);  ///< 各槽位连接状态
    bool m_profileLoaded = false;       ///< 型号、案例和指标是否成功解析

    QGridLayout *m_cardGrid = nullptr;  ///< 卡片网格布局
    QTimer *m_validationTimer = nullptr;///< 500ms校验节拍定时器
    QLabel *m_currentMark = nullptr;    ///< 当前工位标识
    QLabel *m_currentTitle = nullptr;   ///< 当前继电器型号
    QLabel *m_currentSubtitle = nullptr;///< 电压、触点和样品摘要
    QPushButton *m_modeButton = nullptr;///< 单台/8工位切换按钮
    QPushButton *m_actionButton = nullptr; ///< 校验并开始任务按钮

    SubTaskRepo *m_subTaskRepo = nullptr;       ///< sub_task 落库（含 slot）
    MeasureRecordRepo *m_measureRepo = nullptr; ///< measure_record 落库（含 slot）
    QMap<int, QString> m_slotSubTaskId;         ///< 各槽位当前执行 sub_task_id
};

#endif // TASKEXECUTEVIEW_H
