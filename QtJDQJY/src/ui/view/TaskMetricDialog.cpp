/** @file TaskMetricDialog.cpp @brief 测量详情 QML 界面与数据库快照同步。 */
#include "TaskMetricDialog.h"
#include "ui/DisplayMode.h"
#include "service/ArchiveService.h"

#include <QGuiApplication>
#include <QMap>
#include <QHash>
#include <QSet>
#include <QThread>
#include <QCoreApplication>
#include <QUuid>
#include <memory>
#include "persist/Database.h"
#include <QQuickItem>
#include <QScreen>
#include <QShowEvent>
#include <QTimer>
#include <QEvent>
#include <algorithm>
#include <utility>

namespace {
/** @brief 说明固件取值方式，界面显示已落库的实测结果。 */
QString metricFormula(int itemBit)
{
    switch (itemBit) {
    case 0:  return QStringLiteral("计算：线圈电压中值与电流中值相乘后取绝对值");
    case 1:  return QStringLiteral("计算：线圈电压中值的绝对值 ÷ 线圈电流中值的绝对值");
    case 2:  return QStringLiteral("取值：四组触点均确认切换到 NO 后，取 AMC 线圈电压窗口中值");
    case 3:  return QStringLiteral("取值：[释放电压，吸合电压]，两端实测均有效才发布有效区间");
    case 4:  return QStringLiteral("取值：PH13 下降沿或四组触点全部恢复 NC 稳态时，取 AMC 线圈电压窗口最小值");
    case 5:  return QStringLiteral("计算：ADC 电压经前端增益反算为触点压降，再除以恒流源电流");
    case 6:  return QStringLiteral("计算：目标 NO 首次闭合时刻 − 线圈上电时刻；窗口末端须确认触点稳定");
    case 7:  return QStringLiteral("计算：目标 NC 首次闭合时刻 − 线圈断电时刻；窗口末端须确认触点稳定");
    case 8:  return QStringLiteral("计算：吸合阶段目标 NO 末次有效闭合时刻 − 首次闭合时刻");
    case 9:  return QStringLiteral("计算：原触点首次可靠断开时刻 - 线圈上电时刻");
    case 10: return QStringLiteral("计算：原触点首次可靠断开时刻 - 线圈断电时刻");
    case 11: return QStringLiteral("计算：释放阶段目标 NC 末次有效闭合时刻 − 首次闭合时刻");
    default: return QStringLiteral("计算：由MCU按指标定义计算");
    }
}

/**
 * @brief 按指标类型把故障位图解码为中文说明。
 *
 * 线圈类（功率/阻抗）与接触/时间类使用两套位语义，见
 * docs/协议/继电器测试指标计算说明.md §4.3 与 §13。
 */
QString decodeFaultFlags(quint32 flags, int itemBit)
{
    if (flags == 0U)
        return QStringLiteral("无");
    QStringList texts;
    const auto addBit = [&texts, flags](int bit, const QString &text) {
        if ((flags & (1U << bit)) != 0U)
            texts.append(text);
    };
    if (itemBit <= 1) {
        addBit(0, QStringLiteral("线圈疑似开路(U≥5V且I≤1mA)"));
        addBit(1, QStringLiteral("线圈疑似短路(I≥10mA且R≤1Ω)"));
        addBit(2, QStringLiteral("线圈过流(I≥2A)"));
        addBit(3, QStringLiteral("ADC饱和(预留)"));
        addBit(8, QStringLiteral("本轮无线圈有效样本"));
    } else {
        addBit(0, QStringLiteral("ADS1278无有效帧"));
        addBit(1, QStringLiteral("触点测试电流不足"));
        addBit(2, QStringLiteral("触点换算失败/负电阻/接近满量程"));
        addBit(3, QStringLiteral("比较器边沿队列溢出"));
        addBit(4, QStringLiteral("动作开始前触点初态错误"));
        addBit(5, QStringLiteral("窗口末端未稳定闭合"));
        addBit(6, QStringLiteral("动作顺序异常(目标先闭合、源后断开)"));
        addBit(7, QStringLiteral("比较器捕获模块不可用"));
    }
    if (texts.isEmpty())
        return QStringLiteral("0x%1（含未定义位）").arg(flags, 0, 16);
    return texts.join(QStringLiteral("；"));
}

/** @brief 按当前型号规则生成上下限文字。 */
QString ruleRangeText(const RelayMetricRule &rule)
{
    if (rule.hasMin && rule.hasMax && rule.minValue == rule.maxValue)
        return QStringLiteral("%1 %2").arg(rule.minValue, 0, 'f', 3).arg(rule.unit);
    if (rule.hasMin && rule.hasMax) {
        return QStringLiteral("%1 ～ %2 %3")
            .arg(rule.minValue, 0, 'f', 3)
            .arg(rule.maxValue, 0, 'f', 3)
            .arg(rule.unit);
    }
    if (rule.hasMin)
        return QStringLiteral("≥ %1 %2").arg(rule.minValue, 0, 'f', 3).arg(rule.unit);
    if (rule.hasMax)
        return QStringLiteral("≤ %1 %2").arg(rule.maxValue, 0, 'f', 3).arg(rule.unit);
    return QStringLiteral("—");
}

/** @brief 将判定枚举转换为界面文本。 */
QString outcomeText(const MeasureRecord *record)
{
    if (record == nullptr)
        return QStringLiteral("等待");
    switch (record->outcome()) {
    case TestOutcome::Pass: return QStringLiteral("通过");
    case TestOutcome::Fail: return QStringLiteral("不通过");
    case TestOutcome::Pending: return QStringLiteral("仅记录");
    }
    return QStringLiteral("仅记录");
}

/** @brief 返回判定状态对应的工业界面颜色。 */
QColor outcomeColor(const MeasureRecord *record)
{
    if (record == nullptr)
        return QColor(QStringLiteral("#8ea6c7"));
    if (record->outcome() == TestOutcome::Pass)
        return QColor(QStringLiteral("#46d69a"));
    if (record->outcome() == TestOutcome::Fail)
        return QColor(QStringLiteral("#ff6474"));
    return QColor(QStringLiteral("#f0b84b"));
}


QMap<int, QVariantList> formatRounds(const TaskMetricSnapshot &snapshot,
                                      const QMap<int, QList<MeasureRecord>> &recordsByCycle,
                                      const QSet<int> &changedCycles, bool running)
{
    const auto tr = [](const char *text) { return TaskMetricDialog::tr(text); };
    QMap<int, QVariantList> cycles;
    // 按轮次索引已上报的指标，避免为每条预留规则反复扫描和转换整轮明细。
    QHash<int, QHash<int, QSet<QString>>> reportedChannels;
    for (int cycle : changedCycles) cycles.insert(cycle, {});
    const auto standard = [&snapshot](int bit, const QString &channel, const QString &unit, int linkId)
        -> std::pair<QString, QString> {
        if (const auto *rule = matchingStandard(snapshot.profile.metrics, bit, channel, unit, linkId))
            return {ruleRangeText(*rule), {}};
        if (const auto *rule = matchingStandard(snapshot.modelStandards, bit, channel, unit, -1))
            return {ruleRangeText(*rule), QObject::tr("参考标准来源：当前型号指标库")};
        if (const auto *rule = matchingStandard(snapshot.defaultStandards, bit, channel, unit, -1))
            return {ruleRangeText(*rule), QObject::tr("参考标准来源：指标库默认值")};
        return {QStringLiteral("—"), {}};
    };
    for (int cycle : changedCycles) {
        const auto cycleRecords = recordsByCycle.constFind(cycle);
        if (cycleRecords == recordsByCycle.cend())
            continue;
        for (const auto &record : cycleRecords.value()) {
            reportedChannels[cycle][record.itemBit()].insert(record.channel());
            // 已上报的结果只显示判定时随记录保存的限值。
            RelayMetricRule appliedRule{};
            appliedRule.unit = record.unit();
            appliedRule.hasMin = record.minimum().has_value();
            appliedRule.hasMax = record.maximum().has_value();
            appliedRule.minValue = record.minimum().value_or(0.0);
            appliedRule.maxValue = record.maximum().value_or(0.0);
            const QString range = appliedRule.hasMin || appliedRule.hasMax
                ? ruleRangeText(appliedRule) : tr("无判定限值");
            const QString formula = metricFormula(record.itemBit());
            const QString value = record.valid()
                ? QStringLiteral("%1 %2").arg(record.value(), 0, 'f', 3).arg(record.unit())
                : tr("无效");
            cycles[record.cycleNo()].append(QVariantMap{
                {"itemBit", record.itemBit()},
                {"label", record.itemName()}, {"channel", record.channel()}, {"value", value},
                {"outcome", outcomeText(&record)}, {"outcomeColor", outcomeColor(&record)},
                {"rule", range},
                {"formula", formula},
                {"fault", record.faultFlags() ? decodeFaultFlags(record.faultFlags(), record.itemBit()) : QString()}
            });
        }
    }
    // 用快照预留测量项的位置，等待上报期间不生成实测值。
    for (const auto &rule : snapshot.profile.metrics) {
        const bool stepVoltage = rule.itemBit >= 2 && rule.itemBit <= 4;
        if (snapshot.records.isEmpty() && !running && !stepVoltage)
            continue;
        if (cycles.isEmpty())
            cycles.insert(1, QVariantList());
        QStringList channels{rule.channel};
        if (rule.itemBit == 5 && (rule.channel == QStringLiteral("NC")
                                 || rule.channel == QStringLiteral("NO"))) {
            channels.clear();
            for (int group = 1; group <= snapshot.profile.contactGroups; ++group)
                channels.append(rule.channel + QString::number(group));
        }
        for (auto it = cycles.begin(); it != cycles.end(); ++it) {
            auto &records = it.value();
            for (const QString &channel : channels) {
                auto &seen = reportedChannels[it.key()][rule.itemBit];
                const bool reported = stepVoltage || channel.isEmpty()
                    ? !seen.isEmpty() : seen.contains(channel);
                if (!reported) {
                    const auto [range, source] = standard(rule.itemBit, channel, rule.unit, rule.linkId);
                    records.append(QVariantMap{
                        {"itemBit", rule.itemBit}, {"label", rule.name}, {"channel", channel},
                        {"value", QStringLiteral("—")},
                        {"rule", range},
                        {"formula", source}
                    });
                    seen.insert(channel);
                }
            }
        }
    }
    return cycles;
}
}

TaskMetricDialog::TaskMetricDialog(TaskMetricService *service,
                                   const QString &subTaskId,
                                   bool running,
                                   QWindow *parent, const QString &archivePath)
    : QQuickView()
    , m_service(service)
    , m_subTaskId(subTaskId)
    , m_running(running)
    , m_archivePath(archivePath)
    , m_deleteOnClose(parent != nullptr)
    , m_refreshTimer(new QTimer(this))
{
    setObjectName(QStringLiteral("TaskMetricDialog"));
    setTitle(tr("测量详情"));
    // 详情与主窗口统一使用系统标题栏，允许独立最小化、最大化和关闭。
    setFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowSystemMenuHint
             | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    setModality(Qt::NonModal);
    if (parent) {
        setTransientParent(parent);
        connect(parent, &QObject::destroyed, this, &QObject::deleteLater);
    }
    resize(1180, 740);
    setResizeMode(QQuickView::SizeRootObjectToView);
    setInitialProperties({{"touchMode", DisplayMode::touchEnabled()},
                          {"followLatest", running},
                          {"reportsAvailable", parent != nullptr},
                          {"liveText", running ? tr("执行中") : QString()}});
    setSource(QUrl(QStringLiteral("qrc:/qml/TaskMetrics.qml")));
    if (auto *page = rootObject()) {
        page->setProperty("roundModel", QVariant::fromValue(static_cast<QAbstractItemModel *>(&m_roundModel)));
        connect(page, SIGNAL(closeRequested()), this, SLOT(close()));
        connect(page, SIGNAL(reportsRequested()), this, SLOT(openReports()));
    }

    m_refreshTimer->setInterval(500);
    connect(m_refreshTimer, &QTimer::timeout, this, &TaskMetricDialog::reloadRecords);
    if (m_running)
        m_refreshTimer->start();
    if (!m_running && !m_subTaskId.isEmpty() && m_service)
        loadHistory();
    else
        reloadRecords();
}

void TaskMetricDialog::openReports()
{
    auto *window = transientParent();
    // 校验报告是主窗口页面栈的第 2 页。
    if (!window || !QMetaObject::invokeMethod(window, "switchView", Q_ARG(int, 1)))
        return;
    window->raise();
    window->requestActivate();
    close();
}

void TaskMetricDialog::showEvent(QShowEvent *event)
{
    QQuickView::showEvent(event);
    if (m_initialPlacementDone || windowState() != Qt::WindowNoState)
        return;
    // 只在首次打开时适配工作区，保留用户恢复窗口后的尺寸和位置。
    m_initialPlacementDone = true;
    const auto *screen = transientParent() ? transientParent()->screen() : this->screen();
    const QRect available = screen ? screen->availableGeometry() : QRect(0, 0, 1280, 800);
    resize(qMin(1180, qMax(1, available.width() - 32)),
           qMin(740, qMax(1, available.height() - 64)));
    setPosition(available.center() - QPoint(width() / 2, height() / 2));
    const QSize initialSize = size();
    QTimer::singleShot(0, this, [this, available, initialSize] {
        auto *page = rootObject();
        if (!page || !isVisible() || windowState() != Qt::WindowNoState || size() != initialSize)
            return;
        QVariant contentHeight;
        if (!QMetaObject::invokeMethod(page, "compactStepHeight", Q_RETURN_ARG(QVariant, contentHeight)))
            return;
        const int requestedHeight = contentHeight.toInt();
        if (requestedHeight > 0 && requestedHeight < height()) {
            resize(width(), requestedHeight);
            setPosition(available.center() - QPoint(width() / 2, height() / 2));
        }
    });
}

bool TaskMetricDialog::event(QEvent *event)
{
    const bool closing = event->type() == QEvent::Close;
    const bool handled = QQuickView::event(event);
    if (closing && event->isAccepted() && m_deleteOnClose)
        deleteLater();
    return handled;
}

void TaskMetricDialog::updateLiveState(quint8 state, quint8,
                                       quint16 cycleIndex, quint16)
{
    auto *page = rootObject();
    if (!page)
        return;
    if (m_running && state >= 1U && state <= 10U) {
        m_liveCompletedRounds = qMax(m_liveCompletedRounds, int(cycleIndex));
        page->setProperty("completedRounds", qBound(0, m_liveCompletedRounds,
            qMax(1, page->property("plannedRounds").toInt())));
    }
    if (state == 9U) {
        m_running = false;
        page->setProperty("liveText", QString());
        reloadRecords();
    } else if (state == 10U) {
        page->setProperty("liveText", tr("故障告警"));
    } else if (state >= 1U && state <= 8U) {
        page->setProperty("liveText", page->property("showRoundNumbers").toBool()
            ? tr("执行中 · 第%1轮").arg(qMax(1, m_liveCompletedRounds))
            : tr("执行中"));
    }
}

void TaskMetricDialog::reloadRecords()
{
    auto *page = rootObject();
    if (!page || !m_service)
        return;
    const bool initial = m_snapshot.subTaskId.isEmpty();
    QString error;
    if (!(m_archivePath.isEmpty()
          ? (initial ? m_service->load(m_subTaskId, &m_snapshot, &error)
                     : m_service->refresh(&m_snapshot, &error))
          : ArchiveService::load(m_archivePath, m_subTaskId, &m_snapshot, &error))) {
        page->setProperty("errorText", error);
        return;
    }
    renderSnapshot();
}

void TaskMetricDialog::loadHistory()
{
    const QString databasePath = Database::instance()->filePath();
    const QString archivePath = m_archivePath;
    const QString subTaskId = m_subTaskId;
    struct Result {
        bool ok = false;
        QString error;
        TaskMetricSnapshot snapshot;
        QMap<int, QList<MeasureRecord>> recordsByCycle;
        QMap<int, QVariantList> rounds;
    };
    auto result = std::make_shared<Result>();
    if (auto *page = rootObject()) {
        page->setProperty("loadingReport", true);
        page->setProperty("liveText", tr("正在读取报告…"));
    }
    auto *worker = QThread::create([databasePath, archivePath, subTaskId, result] {
        const auto load = [&] {
            if (!archivePath.isEmpty()) {
                result->ok = ArchiveService::load(archivePath, subTaskId, &result->snapshot, &result->error);
                return;
            }
            Database database(QUuid::createUuid().toString());
            if (!database.openReadOnly(databasePath)) {
                result->error = database.lastError();
                if (result->error.isEmpty()) result->error = QStringLiteral("主库路径未配置或不可读取");
                return;
            }
            QString resolved;
            if (!ArchiveService::resolve(subTaskId, &resolved, &result->error, &database)) return;
            TaskMetricService service;
            result->ok = resolved.isEmpty()
                ? service.load(subTaskId, &result->snapshot, &result->error, &database)
                : ArchiveService::load(resolved, subTaskId, &result->snapshot, &result->error);
        };
        load();
        if (!result->ok)
            return;

        // 历史报告一次性整理全部轮次，避免完成读取后占用界面线程。
        QSet<int> cycles;
        for (const auto &record : std::as_const(result->snapshot.records)) {
            result->recordsByCycle[record.cycleNo()].append(record);
            cycles.insert(record.cycleNo());
        }
        if (cycles.isEmpty())
            cycles.insert(1);
        result->rounds = formatRounds(result->snapshot, result->recordsByCycle, cycles, false);
    });
    // The worker captures values only. Closing the dialog disconnects this completion
    // without waiting for file I/O; application shutdown still joins outstanding reads.
    connect(worker, &QThread::finished, this, [this, result] {
        auto *page = rootObject();
        if (!page) return;
        page->setProperty("loadingReport", false);
        page->setProperty("liveText", QString());
        page->setProperty("errorText", result->error);
        if (!result->ok) return;
        m_snapshot = std::move(result->snapshot);
        m_cycleRecords = std::move(result->recordsByCycle);
        renderSnapshot(&result->rounds);
    });
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, worker, [worker] { worker->wait(); });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}

void TaskMetricDialog::renderSnapshot(const QMap<int, QVariantList> *preparedRounds)
{
    auto *page = rootObject();
    if (!page) return;
    const bool initial = m_lastRecordCount < 0;
    const auto &snapshot = m_snapshot;
    page->setProperty("errorText", QString());
    setTitle(tr("%1 · %2 · %3")
        .arg(snapshot.slot >= 0 ? tr("工位 %1").arg(snapshot.slot + 1, 2, 10, QLatin1Char('0')) : tr("历史任务"),
             snapshot.modelName.isEmpty() ? snapshot.modelCode : snapshot.modelName, snapshot.testCaseName));
    page->setProperty("heading", title());
    page->setProperty("dutSerial", snapshot.profile.dutSerial);
    page->setProperty("showRoundNumbers", snapshot.plannedCycleCount > 1);

    page->setProperty("hasMeasurements", !snapshot.records.isEmpty());
    page->setProperty("plannedRounds", snapshot.plannedCycleCount);

    const QString status = snapshot.result.trimmed().toUpper();
    const bool completed = status == QStringLiteral("PASS") || status == QStringLiteral("FAIL");
    const bool aborted = status == QStringLiteral("ABORTED");
    page->setProperty("completedRounds", m_running && !completed && !aborted
        ? qBound(0, qMax(snapshot.completedCycleCount, m_liveCompletedRounds), qMax(1, snapshot.plannedCycleCount))
        : snapshot.completedCycleCount);
    page->setProperty("finishedText", completed ? tr("已完成") : aborted ? tr("已中止") : QString());
    page->setProperty("finishedTone", completed ? QStringLiteral("pass") : QStringLiteral("neutral"));
    QString emptyText = status == QStringLiteral("ABORTED")
        ? tr("试验已中止，本报告没有保存测量记录。")
        : tr("本报告暂无测量记录。");
    page->setProperty("emptyText", emptyText);
    if (completed || aborted) {
        m_running = false;
        page->setProperty("liveText", QString());
        m_refreshTimer->stop();
    }
    page->setProperty("showEmptyMessage", !m_running && snapshot.records.isEmpty());
    if (preparedRounds) {
        m_lastRecordCount = snapshot.records.size();
        m_lastContactGroups = snapshot.profile.contactGroups;
        updateRoundView(*preparedRounds, true);
        return;
    }
    if (!initial && !completed && !aborted && snapshot.records.size() == m_lastRecordCount)
        return;
    const bool rebuild = initial || completed || aborted
        || (m_lastRecordCount == 0 && !snapshot.records.isEmpty())
        || snapshot.records.size() < m_lastRecordCount
        || snapshot.profile.contactGroups != m_lastContactGroups;
    QSet<int> changedCycles;
    if (rebuild) m_cycleRecords.clear();
    const int start = rebuild ? 0 : qMax(0, m_lastRecordCount);
    for (qsizetype i = start; i < snapshot.records.size(); ++i) {
        const auto &record = snapshot.records.at(i);
        m_cycleRecords[record.cycleNo()].append(record);
        changedCycles.insert(record.cycleNo());
    }
    if (m_cycleRecords.isEmpty()) changedCycles.insert(1);
    m_lastRecordCount = snapshot.records.size();
    m_lastContactGroups = snapshot.profile.contactGroups;
    updateRoundView(formatRounds(snapshot, m_cycleRecords, changedCycles, m_running), rebuild);
}

void TaskMetricDialog::updateRoundView(const QMap<int, QVariantList> &cycles, bool rebuild)
{
    auto *page = rootObject();
    if (!page)
        return;
    m_roundModel.updateRounds(cycles, rebuild);
    // The compact single-round sizing helper uses only this small compatibility snapshot.
    if (m_roundModel.rowCount() == 1 && !cycles.isEmpty()) {
        const auto it = cycles.cbegin();
        page->setProperty("rounds", QVariantList{QVariantMap{{"cycle", it.key()}, {"records", it.value()}}});
    }
    if (page->property("followLatest").toBool())
        QMetaObject::invokeMethod(page, "showLatestRound");
}
