/**
 * @file RelayWorkstationCard.cpp
 * @brief 工位继电器状态卡片控件实现。
 *
 * Author : LiangJie
 * Created: 2026-05-07
 */
#include "RelayWorkstationCard.h"

#include "ui/Theme.h"
#include <QDebug>

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStyle>
#include <QVBoxLayout>

/**
 * @brief 卡片内部使用的紧凑继电器示意图。
 *
 * 该控件只绘制线圈和4组COM/NC/NO转换触点，适合4×2卡片布局，
 * 不依赖协议或测试业务状态。
 */
class RelayContactSketch : public QWidget
{
public:
    explicit RelayContactSketch(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setMinimumHeight(92);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    /** @brief 设置触点当前是否吸合并触发重绘。 */
    void setEnergized(bool energized)
    {
        if (m_energized == energized)
            return;
        m_energized = energized;
        update();
    }

protected:
    /** @brief 绘制线圈和4组转换触点（自绘）。 */
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        // ===== 左侧线圈区 =====
        const QRectF canvas = rect().adjusted(8, 8, -8, -8);
        const qreal coilWidth = qMin<qreal>(70.0, canvas.width() * 0.22);
        const QRectF coilRect(canvas.left(), canvas.center().y() - 28.0, coilWidth, 56.0);

        painter.setPen(QPen(QColor(255, 207, 90, 110), 1.2));
        painter.setBrush(QColor(255, 207, 90, 15));
        painter.drawRoundedRect(coilRect, 8, 8);
        painter.setPen(Theme::TextDim);
        painter.drawText(coilRect.adjusted(0, 7, 0, -27), Qt::AlignCenter, QStringLiteral("线圈"));
        painter.setPen(Theme::Amber);
        painter.drawText(coilRect.adjusted(0, 26, 0, -7), Qt::AlignCenter, m_coilText);

        // ===== 右侧 4 组 COM/NC/NO 转换触点 =====
        const qreal contactsLeft = coilRect.right() + 28.0;
        const qreal available = qMax<qreal>(80.0, canvas.right() - contactsLeft);
        const qreal spacing = available / 4.0;
        for (int i = 0; i < 4; ++i) {
            const qreal x = contactsLeft + spacing * (i + 0.5);
            const qreal topY = canvas.center().y() - 29.0;
            const qreal bottomY = canvas.center().y() + 25.0;
            const QPointF com(x, topY);
            const QPointF nc(x - 10.0, bottomY);
            const QPointF no(x + 10.0, bottomY);

            painter.setBrush(QColor("#08111f"));
            painter.setPen(QPen(Theme::Cyan, 2));
            painter.drawEllipse(com, 4.2, 4.2);
            painter.setPen(QPen(Theme::Lime, 2));
            painter.drawEllipse(nc, 4.0, 4.0);
            painter.setPen(QPen(Theme::Cyan, 2));
            painter.drawEllipse(no, 4.0, 4.0);

            painter.setPen(QPen(m_energized ? Theme::Cyan : Theme::Lime, 2.3,
                                Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(com + QPointF(0, 5),
                             (m_energized ? no : nc) - QPointF(0, 5));

            painter.setPen(Theme::TextDim);
            const QRectF labelRect(x - spacing / 2.0, bottomY + 7.0, spacing, 16.0);
            painter.drawText(labelRect, Qt::AlignCenter, QStringLiteral("G%1").arg(i + 1));
        }
    }

public:
    /** @brief 设置线圈电阻显示文本。 */
    void setCoilText(const QString &text)
    {
        m_coilText = text;
        update();
    }

private:
    bool m_energized = false;             ///< 是否吸合
    QString m_coilText = QStringLiteral("—"); ///< 线圈电阻文本
};

/**
 * @brief 构造函数：搭建工位卡片的完整 UI。
 * @param slotIndex 0基工位编号
 * @param parent    父窗口指针
 *
 * 布局自上而下：头部（工位号 + 状态标签）→ QStackedWidget 主体
 * （未识别占位页 / 已识别详情页：型号栏 + 示意图 + 任务快照 + 型号/方案下拉框）。
 * 初始状态为未识别。
 */
RelayWorkstationCard::RelayWorkstationCard(int slotIndex, QWidget *parent)
    : QFrame(parent), m_slotIndex(slotIndex)
{
    setObjectName(QStringLiteral("RelayWorkstationCard"));
    setProperty("selected", false);
    setProperty("state", QStringLiteral("idle"));
    setProperty("connected", false);
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(11, 9, 11, 10);
    root->setSpacing(6);

    auto *header = new QHBoxLayout();
    header->setSpacing(6);

    // 连接指示灯：8x8 圆点，绿=在线，灰=离线
    m_ledLabel = new QLabel(this);
    m_ledLabel->setObjectName(QStringLiteral("WorkstationLed"));
    m_ledLabel->setFixedSize(8, 8);

    auto *slotLabel = new QLabel(QStringLiteral("#%1").arg(slotIndex + 1), this);
    slotLabel->setObjectName(QStringLiteral("WorkstationSlot"));
    m_stateLabel = new QLabel(QStringLiteral("未识别"), this);
    m_stateLabel->setObjectName(QStringLiteral("WorkstationState"));
    m_stateLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    header->addWidget(m_ledLabel);
    header->addWidget(slotLabel);
    header->addStretch(1);
    header->addWidget(m_stateLabel);
    root->addLayout(header);

    m_bodyStack = new QStackedWidget(this);

    auto *placeholderPage = new QWidget(m_bodyStack);
    auto *placeholderLayout = new QVBoxLayout(placeholderPage);
    placeholderLayout->setContentsMargins(0, 0, 0, 0);
    placeholderLayout->addStretch(1);
    m_placeholder = new QLabel(QStringLiteral("⌗\n\n未识别"), placeholderPage);
    m_placeholder->setObjectName(QStringLiteral("WorkstationPlaceholder"));
    m_placeholder->setAlignment(Qt::AlignCenter);
    placeholderLayout->addWidget(m_placeholder);
    placeholderLayout->addStretch(1);
    m_bodyStack->addWidget(placeholderPage);

    auto *recognizedPage = new QWidget(m_bodyStack);
    auto *recognizedLayout = new QVBoxLayout(recognizedPage);
    recognizedLayout->setContentsMargins(0, 0, 0, 0);
    recognizedLayout->setSpacing(6);

    auto *modelBar = new QFrame(recognizedPage);
    modelBar->setObjectName(QStringLiteral("WorkstationModelBar"));
    auto *modelLayout = new QHBoxLayout(modelBar);
    modelLayout->setContentsMargins(9, 0, 9, 0);
    m_modelLabel = new QLabel(QStringLiteral("—"), modelBar);
    m_modelLabel->setObjectName(QStringLiteral("WorkstationModel"));
    m_voltageLabel = new QLabel(QStringLiteral("—"), modelBar);
    m_voltageLabel->setObjectName(QStringLiteral("WorkstationVoltage"));
    modelLayout->addWidget(m_modelLabel);
    modelLayout->addStretch(1);
    modelLayout->addWidget(m_voltageLabel);
    recognizedLayout->addWidget(modelBar);

    auto *diagramFrame = new QFrame(recognizedPage);
    diagramFrame->setObjectName(QStringLiteral("WorkstationDiagram"));
    auto *diagramLayout = new QVBoxLayout(diagramFrame);
    diagramLayout->setContentsMargins(5, 3, 5, 3);
    m_sketch = new RelayContactSketch(diagramFrame);
    diagramLayout->addWidget(m_sketch);
    recognizedLayout->addWidget(diagramFrame, 1);

    // 任务快照区只展示已校验的业务数据，不包含协议字节。
    auto *profileFrame = new QFrame(recognizedPage);
    profileFrame->setObjectName(QStringLiteral("WorkstationProfilePanel"));
    auto *profileLayout = new QVBoxLayout(profileFrame);
    profileLayout->setContentsMargins(8, 5, 8, 5);
    profileLayout->setSpacing(2);
    auto *profileHeader = new QHBoxLayout();
    profileHeader->setSpacing(6);
    m_profileModeLabel = new QLabel(QStringLiteral("等待解析"), profileFrame);
    m_profileModeLabel->setObjectName(QStringLiteral("WorkstationProfileMode"));
    m_profileParameterLabel = new QLabel(QStringLiteral("—"), profileFrame);
    m_profileParameterLabel->setObjectName(QStringLiteral("WorkstationProfileParameter"));
    m_profileParameterLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    profileHeader->addWidget(m_profileModeLabel);
    profileHeader->addStretch(1);
    profileHeader->addWidget(m_profileParameterLabel);
    m_profileMetricLabel = new QLabel(QStringLiteral("指标：—"), profileFrame);
    m_profileMetricLabel->setObjectName(QStringLiteral("WorkstationProfileMetrics"));
    m_profileMetricLabel->setToolTip(QStringLiteral("尚未生成任务快照"));
    profileLayout->addLayout(profileHeader);
    profileLayout->addWidget(m_profileMetricLabel);
    recognizedLayout->addWidget(profileFrame);

    auto *selectors = new QHBoxLayout();
    selectors->setSpacing(6);
    m_typeCombo = new QComboBox(recognizedPage);
    m_typeCombo->setObjectName(QStringLiteral("WorkstationCombo"));
    // 型号选项由业务层从数据库加载，UI不维护硬编码型号清单。
    m_planCombo = new QComboBox(recognizedPage);
    m_planCombo->setObjectName(QStringLiteral("WorkstationCombo"));
    selectors->addWidget(m_typeCombo, 1);
    selectors->addWidget(m_planCombo, 1);
    recognizedLayout->addLayout(selectors);
    m_reportButton = new QPushButton(QStringLiteral("查看校验报告"), recognizedPage);
    m_reportButton->setObjectName(QStringLiteral("GhostBtn"));
    m_reportButton->setVisible(false);
    recognizedLayout->addWidget(m_reportButton);
    m_bodyStack->addWidget(recognizedPage);

    root->addWidget(m_bodyStack, 1);

    connect(m_typeCombo, &QComboBox::currentTextChanged, this,
            [this](const QString &text) { emit relayTypeChanged(m_slotIndex, text); });
    connect(m_planCombo, &QComboBox::currentTextChanged, this,
            [this](const QString &text) { emit testPlanChanged(m_slotIndex, text); });
    connect(m_reportButton, &QPushButton::clicked, this,
            [this]() { emit reportRequested(m_slotIndex); });

    setRecognized(false);
}

/**
 * @brief 切换已识别/未识别状态。
 * @param recognized true 显示详情页，false 显示占位页并复位状态为 Idle
 */
void RelayWorkstationCard::setRecognized(bool recognized)
{
    m_recognized = recognized;
    m_bodyStack->setCurrentIndex(recognized ? 1 : 0);
    setProperty("recognized", recognized);
    if (!recognized)
        setState(State::Idle, QStringLiteral("未识别"));
    refreshStyle();
}

/**
 * @brief 设置卡片选中态（更新 QSS 动态属性并重绘边框高亮）。
 * @param selected 是否选中
 */
void RelayWorkstationCard::setSelected(bool selected)
{
    setProperty("selected", selected);
    refreshStyle();
}

/**
 * @brief 写入扫码匹配后的继电器与方案信息，并切到已识别页。
 * @param model          继电器型号
 * @param voltage        额定线圈电压
 * @param coilResistance 线圈电阻显示文本
 * @param sampleCode     样品编号
 * @param plans          当前型号可用的测试方案列表
 *
 * 更新下拉框时用 QSignalBlocker 屏蔽信号，避免回灌 relayTypeChanged/testPlanChanged。
 */
void RelayWorkstationCard::setRelay(const QString &model,
                                    const QString &voltage,
                                    const QString &coilResistance,
                                    const QString &sampleCode,
                                    const QStringList &plans)
{
    m_sampleCode = sampleCode;
    m_modelLabel->setText(model);
    m_voltageLabel->setText(voltage);
    m_sketch->setCoilText(coilResistance);

    {
        const QSignalBlocker blocker(m_typeCombo);
        const int index = m_typeCombo->findText(model);
        if (index < 0)
            m_typeCombo->addItem(model);
        m_typeCombo->setCurrentText(model);
    }
    {
        const QSignalBlocker blocker(m_planCombo);
        m_planCombo->clear();
        m_planCombo->addItems(plans);
    }

    setProfileSummary(QStringLiteral("等待解析"),
                      QStringLiteral("—"),
                      QStringLiteral("指标：—"));

    setRecognized(true);
    setState(State::Idle, QStringLiteral("待校验"));
}

/**
 * @brief 设置卡片顶部状态文字与颜色。
 * @param state 语义状态枚举，映射为 QSS 动态属性值
 * @param text  状态显示文本
 */
void RelayWorkstationCard::setState(State state, const QString &text)
{
    QString propertyValue = QStringLiteral("idle");
    switch (state) {
    case State::Checking:  propertyValue = QStringLiteral("checking"); break;
    case State::Validated: propertyValue = QStringLiteral("validated"); break;
    case State::Running:   propertyValue = QStringLiteral("running"); break;
    case State::Completed: propertyValue = QStringLiteral("completed"); break;
    case State::Stopped:   propertyValue = QStringLiteral("stopped"); break;
    case State::Failed:    propertyValue = QStringLiteral("failed"); break;
    case State::Idle:      break;
    }
    setProperty("state", propertyValue);
    m_stateLabel->setProperty("state", propertyValue);
    m_stateLabel->setText(text);
    refreshStyle();
}

/**
 * @brief 更新任务快照区三行摘要（空文本回落为占位符）。
 * @param modeText      测试模式文本
 * @param parameterText 模式参数文本
 * @param metricText    指标摘要文本（同时写入 ToolTip）
 */
void RelayWorkstationCard::setProfileSummary(const QString &modeText,
                                             const QString &parameterText,
                                             const QString &metricText)
{
    m_profileModeLabel->setText(modeText.isEmpty() ? QStringLiteral("等待解析") : modeText);
    m_profileParameterLabel->setText(parameterText.isEmpty() ? QStringLiteral("—") : parameterText);
    const QString metrics = metricText.isEmpty() ? QStringLiteral("指标：—") : metricText;
    m_profileMetricLabel->setText(metrics);
    m_profileMetricLabel->setToolTip(metrics);
}

/**
 * @brief 用型号目录刷新型号下拉框，尽量保留当前选中项。
 * @param models 数据库中的型号列表
 */
void RelayWorkstationCard::setRelayTypes(const QStringList &models)
{
    const QString previous = m_typeCombo->currentText();
    const QSignalBlocker blocker(m_typeCombo);
    m_typeCombo->clear();
    m_typeCombo->addItems(models);
    if (models.contains(previous))
        m_typeCombo->setCurrentText(previous);
}

/**
 * @brief 同时启用或禁用继电器型号和测试案例选择器。
 * @param enabled true允许编辑；false用于校验、等待应答和任务执行期间锁定配置。
 */
void RelayWorkstationCard::setSelectionEnabled(bool enabled)
{
    m_typeCombo->setEnabled(enabled);
    m_planCombo->setEnabled(enabled);
}

void RelayWorkstationCard::setReportAvailable(bool available)
{
    m_reportButton->setVisible(available);
    m_reportButton->setEnabled(available);
}

/**
 * @brief 透传吸合状态给内部示意图。
 * @param energized true 吸合，false 释放
 */
void RelayWorkstationCard::setEnergized(bool energized)
{
    m_sketch->setEnergized(energized);
}

/** @brief 返回当前选中的测试方案文本。 */
QString RelayWorkstationCard::selectedPlan() const
{
    return m_planCombo->currentText();
}

void RelayWorkstationCard::setSelectedPlan(const QString &plan)
{
    const int index = m_planCombo->findText(plan);
    if (index < 0)
        return;
    const QSignalBlocker blocker(m_planCombo);
    m_planCombo->setCurrentIndex(index);
}

/** @brief 返回当前选中的继电器型号文本。 */
QString RelayWorkstationCard::selectedModel() const
{
    return m_typeCombo->currentText();
}

/**
 * @brief 鼠标点击：仅已识别卡片响应左键并发出 selected 信号。
 * @param event 鼠标事件
 */
void RelayWorkstationCard::mousePressEvent(QMouseEvent *event)
{
    if (m_recognized && event->button() == Qt::LeftButton)
        emit selected(m_slotIndex);
    QFrame::mousePressEvent(event);
}

/**
 * @brief 动态属性变更后重刷 QSS。
 *
 * 对卡片本体与状态标签执行 unpolish/polish，使 selected/state/recognized
 * 等动态属性对应的新样式立即生效。
 */
void RelayWorkstationCard::refreshStyle()
{
    style()->unpolish(this);
    style()->polish(this);
    m_stateLabel->style()->unpolish(m_stateLabel);
    m_stateLabel->style()->polish(m_stateLabel);
    m_ledLabel->style()->unpolish(m_ledLabel);
    m_ledLabel->style()->polish(m_ledLabel);
    update();
}

/**
 * @brief 更新卡片的嵌入式板卡TCP连接状态。
 * @param connected true=在线有心跳，false=离线/超时
 *
 * 驱动两个视觉变化：
 * 1. 卡片 dynamic property \"connected\" → QSS 边框外发光（绿/无）
 * 2. 头部指示灯 QLabel#WorkstationLed → 绿点/灰点
 */
void RelayWorkstationCard::setConnected(bool connected)
{
    if (m_connected == connected)
        return;
    m_connected = connected;
    setProperty("connected", connected);
    m_ledLabel->setProperty("connected", connected);
    refreshStyle();

    qDebug().noquote()
        << QStringLiteral("[Card] setConnected slot=%1 boardId=%2 connected=%3")
               .arg(m_slotIndex).arg(m_slotIndex + 1)
               .arg(connected ? QStringLiteral("true → 绿灯") : QStringLiteral("false → 灰灯"));
}
