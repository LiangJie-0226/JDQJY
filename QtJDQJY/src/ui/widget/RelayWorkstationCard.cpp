/**
 * @file RelayWorkstationCard.cpp
 * @brief 工位继电器状态卡片控件实现。
 *
 * Author : LiangJie
 * Created: 2026-05-07
 */
#include "RelayWorkstationCard.h"

#include "ElidedLabel.h"

#include "ui/Theme.h"
#include <QDebug>

#include <QComboBox>
#include <QEvent>
#include <QGridLayout>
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
 * 该控件绘制线圈和型号定义的COM/NC/NO转换触点，
 * 不依赖协议或测试业务状态。
 */
class RelayContactSketch : public QWidget
{
public:
    explicit RelayContactSketch(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setMinimumHeight(118);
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

    /** @brief 切换单工位大尺寸绘图比例。 */
    void setExpanded(bool expanded)
    {
        m_expanded = expanded;
        setMinimumHeight(expanded ? 280 : 118);
        updateGeometry();
        update();
    }

    /** @brief 按型号设置实际转换触点组数。 */
    void setContactGroups(int groups)
    {
        m_contactGroups = qBound(1, groups, 8);
        update();
    }

protected:
    /** @brief 绘制线圈和当前型号的转换触点（自绘）。 */
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        const QRectF canvas = rect().adjusted(10, 8, -10, -8);
        const qreal coilWidth = qMin<qreal>(m_expanded ? 118.0 : 76.0,
                                            canvas.width() * 0.23);
        const qreal coilHeight = m_expanded ? 90.0 : 62.0;
        const QRectF coilRect(canvas.left() + (m_expanded ? 16.0 : 4.0),
                              canvas.center().y() - coilHeight / 2.0,
                              coilWidth, coilHeight);

        painter.setPen(QPen(QColor(255, 142, 60, 145), 1.2));
        painter.setBrush(QColor(255, 142, 60, 22));
        painter.drawRoundedRect(coilRect, 8, 8);
        painter.setPen(QColor(QStringLiteral("#ff8e3c")));
        painter.drawText(coilRect.adjusted(0, 10, 0, -30), Qt::AlignCenter,
                         QStringLiteral("线圈"));
        painter.drawText(coilRect.adjusted(0, 31, 0, -9), Qt::AlignCenter, m_coilText);

        const qreal contactsLeft = coilRect.right() + (m_expanded ? 54.0 : 34.0);
        const qreal available = qMax<qreal>(80.0, canvas.right() - contactsLeft);
        const qreal spacing = available / qreal(m_contactGroups);
        const qreal ncY = canvas.center().y() - (m_expanded ? 72.0 : 35.0);
        const qreal comY = canvas.center().y() - (m_expanded ? 4.0 : 1.0);
        const qreal noY = canvas.center().y() + (m_expanded ? 62.0 : 29.0);

        painter.setPen(Theme::Lime);
        painter.drawText(QRectF(coilRect.right() + 10.0, ncY - 10.0,
                                contactsLeft - coilRect.right() - 12.0, 20.0),
                         Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("NC"));
        painter.setPen(Theme::Cyan);
        painter.drawText(QRectF(coilRect.right() + 10.0, noY - 10.0,
                                contactsLeft - coilRect.right() - 12.0, 20.0),
                         Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("NO"));
        painter.setPen(Theme::TextDim);
        painter.drawText(QRectF(coilRect.right() + 3.0, comY + 8.0,
                                contactsLeft - coilRect.right(), 20.0),
                         Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("COM"));

        for (int i = 0; i < m_contactGroups; ++i) {
            const qreal x = contactsLeft + spacing * (i + 0.5);
            const QPointF com(x, comY);
            const QPointF nc(x + (m_expanded ? 12.0 : 8.0), ncY);
            const QPointF no(x + (m_expanded ? 15.0 : 10.0), noY);
            const qreal radius = m_expanded ? 5.0 : 3.6;

            painter.setPen(QPen(m_energized ? Theme::TextDim : Theme::Lime, 1.8,
                                m_energized ? Qt::DashLine : Qt::SolidLine,
                                Qt::RoundCap));
            painter.drawLine(com, nc);
            painter.setPen(QPen(Theme::Cyan, 1.4,
                                m_energized ? Qt::SolidLine : Qt::DashLine,
                                Qt::RoundCap));
            painter.drawLine(com, no);

            painter.setPen(Qt::NoPen);
            painter.setBrush(Theme::Lime);
            painter.drawEllipse(nc, radius, radius);
            painter.setBrush(Theme::Text);
            painter.drawEllipse(com, radius, radius);
            painter.setBrush(QColor(QStringLiteral("#08111f")));
            painter.setPen(QPen(Theme::TextDim, 1.5));
            painter.drawEllipse(no, radius, radius);

            painter.setPen(Theme::Text);
            const QRectF labelRect(x - spacing / 2.0,
                                   canvas.bottom() - (m_expanded ? 28.0 : 17.0),
                                   spacing, 20.0);
            painter.drawText(labelRect, Qt::AlignCenter,
                             QStringLiteral("G%1").arg(i + 1));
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
    bool m_expanded = false;              ///< 是否使用单工位大图比例
    int m_contactGroups = 4;               ///< 当前型号转换触点组数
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

    m_headerFrame = new QFrame(this);
    m_headerFrame->setObjectName(QStringLiteral("WorkstationCardHeader"));
    auto *header = new QHBoxLayout(m_headerFrame);
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(6);

    // 连接指示灯：8x8 圆点，绿=在线，灰=离线
    m_ledLabel = new QLabel(this);
    m_ledLabel->setObjectName(QStringLiteral("WorkstationLed"));
    m_ledLabel->setFixedSize(8, 8);

    auto *slotLabel = new QLabel(QStringLiteral("#%1").arg(slotIndex + 1), this);
    slotLabel->setObjectName(QStringLiteral("WorkstationSlot"));
    m_stateLabel = new ElidedLabel(QStringLiteral("未识别"), this);
    m_stateLabel->setObjectName(QStringLiteral("WorkstationState"));
    m_stateLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    header->addWidget(m_ledLabel);
    header->addWidget(slotLabel);
    header->addStretch(1);
    header->addWidget(m_stateLabel);
    root->addWidget(m_headerFrame);

    m_bodyStack = new QStackedWidget(this);

    auto *placeholderPage = new QWidget(m_bodyStack);
    auto *placeholderLayout = new QVBoxLayout(placeholderPage);
    placeholderLayout->setContentsMargins(0, 0, 0, 0);
    placeholderLayout->addStretch(1);
    m_placeholder = new QLabel(QStringLiteral("⌗\n\n等待客户端连接"), placeholderPage);
    m_placeholder->setObjectName(QStringLiteral("WorkstationPlaceholder"));
    m_placeholder->setAlignment(Qt::AlignCenter);
    placeholderLayout->addWidget(m_placeholder);
    placeholderLayout->addStretch(1);
    m_bodyStack->addWidget(placeholderPage);

    auto *recognizedPage = new QWidget(m_bodyStack);
    m_recognizedLayout = new QGridLayout(recognizedPage);
    m_recognizedLayout->setContentsMargins(0, 0, 0, 0);
    m_recognizedLayout->setHorizontalSpacing(14);
    m_recognizedLayout->setVerticalSpacing(8);

    m_modelBar = new QFrame(recognizedPage);
    m_modelBar->setObjectName(QStringLiteral("WorkstationModelBar"));
    auto *modelLayout = new QHBoxLayout(m_modelBar);
    modelLayout->setContentsMargins(9, 0, 9, 0);
    m_singleMarkLabel = new QLabel(QStringLiteral("R%1").arg(slotIndex + 1), m_modelBar);
    m_singleMarkLabel->setObjectName(QStringLiteral("WorkstationSingleMark"));
    m_singleMarkLabel->setAlignment(Qt::AlignCenter);
    m_singleMarkLabel->setFixedSize(38, 38);
    m_modelLabel = new ElidedLabel(QStringLiteral("—"), m_modelBar);
    m_modelLabel->setObjectName(QStringLiteral("WorkstationModel"));
    m_singleSubtitleLabel = new QLabel(QStringLiteral("当前工位 #%1").arg(slotIndex + 1), m_modelBar);
    m_singleSubtitleLabel->setObjectName(QStringLiteral("WorkstationSingleSub"));
    auto *singleTitleColumn = new QVBoxLayout();
    singleTitleColumn->setSpacing(1);
    singleTitleColumn->addWidget(m_modelLabel);
    singleTitleColumn->addWidget(m_singleSubtitleLabel);
    m_voltageLabel = new ElidedLabel(QStringLiteral("—"), m_modelBar);
    m_voltageLabel->setObjectName(QStringLiteral("WorkstationVoltage"));
    m_singleStateLabel = new ElidedLabel(QStringLiteral("待校验"), m_modelBar);
    m_singleStateLabel->setObjectName(QStringLiteral("WorkstationSingleState"));
    modelLayout->addWidget(m_singleMarkLabel);
    modelLayout->addLayout(singleTitleColumn);
    modelLayout->addStretch(1);
    modelLayout->addWidget(m_voltageLabel);
    modelLayout->addWidget(m_singleStateLabel);

    m_sketchTitleLabel = new QLabel(QStringLiteral("触点示意图"), recognizedPage);
    m_sketchTitleLabel->setObjectName(QStringLiteral("WorkstationSketchTitle"));
    m_diagramFrame = new QFrame(recognizedPage);
    m_diagramFrame->setObjectName(QStringLiteral("WorkstationDiagram"));
    auto *diagramLayout = new QVBoxLayout(m_diagramFrame);
    diagramLayout->setContentsMargins(5, 3, 5, 3);
    m_sketch = new RelayContactSketch(m_diagramFrame);
    diagramLayout->addWidget(m_sketch);

    // 任务快照区只展示已校验的业务数据，不包含协议字节。
    m_profileFrame = new QFrame(recognizedPage);
    m_profileFrame->setObjectName(QStringLiteral("WorkstationProfilePanel"));
    auto *profileLayout = new QVBoxLayout(m_profileFrame);
    profileLayout->setContentsMargins(8, 5, 8, 5);
    profileLayout->setSpacing(2);
    auto *profileHeader = new QHBoxLayout();
    profileHeader->setSpacing(6);
    m_profileModeLabel = new QLabel(QStringLiteral("等待解析"), m_profileFrame);
    m_profileModeLabel->setObjectName(QStringLiteral("WorkstationProfileMode"));
    m_profileParameterLabel = new ElidedLabel(QStringLiteral("—"), m_profileFrame);
    m_profileParameterLabel->setObjectName(QStringLiteral("WorkstationProfileParameter"));
    m_profileParameterLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    profileHeader->addWidget(m_profileModeLabel);
    profileHeader->addStretch(1);
    profileHeader->addWidget(m_profileParameterLabel);
    m_profileMetricLabel = new ElidedLabel(QStringLiteral("指标：—"), m_profileFrame);
    m_profileMetricLabel->setObjectName(QStringLiteral("WorkstationProfileMetrics"));
    m_profileMetricLabel->setToolTip(QStringLiteral("尚未生成任务快照"));
    profileLayout->addLayout(profileHeader);
    profileLayout->addWidget(m_profileMetricLabel);

    m_typeCombo = new QComboBox(recognizedPage);
    m_typeCombo->setObjectName(QStringLiteral("WorkstationCombo"));
    // 型号选项由业务层从数据库加载，UI不维护硬编码型号清单。
    m_planCombo = new QComboBox(recognizedPage);
    m_planCombo->setObjectName(QStringLiteral("WorkstationCombo"));
    m_typeCombo->setVisible(false);
    m_planCombo->setVisible(false);

    m_configFrame = new QFrame(recognizedPage);
    m_configFrame->setObjectName(QStringLiteral("WorkstationConfigStrip"));
    m_configFrame->setCursor(Qt::PointingHandCursor);
    m_configFrame->installEventFilter(this);
    auto *configLayout = new QHBoxLayout(m_configFrame);
    configLayout->setContentsMargins(10, 6, 8, 6);
    configLayout->setSpacing(8);
    const auto valueColumn = [this](const QString &caption, ElidedLabel **value) {
        auto *column = new QVBoxLayout();
        column->setSpacing(1);
        auto *captionLabel = new QLabel(caption, this->m_configFrame);
        captionLabel->setObjectName(QStringLiteral("WorkstationConfigCaption"));
        *value = new ElidedLabel(QStringLiteral("未配置"), this->m_configFrame);
        (*value)->setObjectName(QStringLiteral("WorkstationConfigValue"));
        (*value)->setTextInteractionFlags(Qt::NoTextInteraction);
        column->addWidget(captionLabel);
        column->addWidget(*value);
        return column;
    };
    configLayout->addLayout(valueColumn(QStringLiteral("继电器型号"), &m_configModelLabel), 1);
    auto *arrow = new QLabel(QStringLiteral("→"), m_configFrame);
    arrow->setObjectName(QStringLiteral("WorkstationConfigArrow"));
    configLayout->addWidget(arrow);
    configLayout->addLayout(valueColumn(QStringLiteral("测试案例"), &m_configCaseLabel), 1);
    m_configButton = new QPushButton(QStringLiteral("配置"), m_configFrame);
    m_configButton->setObjectName(QStringLiteral("WorkstationConfigButton"));
    m_configButton->setCursor(Qt::PointingHandCursor);
    configLayout->addWidget(m_configButton);

    m_progressButton = new QPushButton(QStringLiteral("任务进度"), recognizedPage);
    m_progressButton->setObjectName(QStringLiteral("WorkstationProgressButton"));
    connect(m_progressButton, &QPushButton::clicked, this,
            [this]() { emit selected(m_slotIndex); });

    m_recognizedLayout->addWidget(m_diagramFrame, 0, 0);
    m_recognizedLayout->addWidget(m_profileFrame, 1, 0);
    m_recognizedLayout->addWidget(m_configFrame, 2, 0);
    m_bodyStack->addWidget(recognizedPage);

    root->addWidget(m_bodyStack, 1);

    connect(m_typeCombo, &QComboBox::currentTextChanged, this,
            [this](const QString &text) {
        refreshConfigurationText();
        emit relayTypeChanged(m_slotIndex, text);
    });
    connect(m_planCombo, &QComboBox::currentTextChanged, this,
            [this](const QString &text) {
        refreshConfigurationText();
        emit testPlanChanged(m_slotIndex, text);
    });
    connect(m_configButton, &QPushButton::clicked, this,
            [this]() { emit configurationRequested(m_slotIndex); });

    setRecognized(false);
    setExpanded(false);
}

/**
 * @brief 切换客户端已连接/等待连接状态。
 * @param recognized true显示工位详情，false显示等待客户端连接占位页
 */
void RelayWorkstationCard::setRecognized(bool recognized)
{
    m_recognized = recognized;
    m_bodyStack->setCurrentIndex(recognized ? 1 : 0);
    setProperty("recognized", recognized);
    if (!recognized)
        setState(State::Idle, QStringLiteral("未连接"));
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

void RelayWorkstationCard::setExpanded(bool expanded)
{
    m_expanded = expanded;
    setProperty("expanded", expanded);
    m_headerFrame->setVisible(!expanded);
    m_modelBar->setVisible(expanded);
    m_singleMarkLabel->setVisible(expanded);
    m_singleSubtitleLabel->setVisible(expanded);
    m_singleStateLabel->setVisible(expanded);
    m_voltageLabel->setVisible(!expanded);
    m_sketchTitleLabel->setVisible(expanded);
    m_progressButton->setVisible(expanded);
    m_configButton->setText(expanded
        ? QStringLiteral("配置型号与测试案例") : QStringLiteral("配置"));
    m_modelLabel->setText(expanded
        ? QStringLiteral("%1 · %2 · %3组转换触点")
              .arg(m_modelText, m_voltageText).arg(m_contactGroups)
        : m_modelText);
    m_sketch->setExpanded(expanded);

    m_recognizedLayout->removeWidget(m_modelBar);
    m_recognizedLayout->removeWidget(m_sketchTitleLabel);
    m_recognizedLayout->removeWidget(m_diagramFrame);
    m_recognizedLayout->removeWidget(m_profileFrame);
    m_recognizedLayout->removeWidget(m_configFrame);
    m_recognizedLayout->removeWidget(m_progressButton);
    if (expanded) {
        m_recognizedLayout->addWidget(m_modelBar, 0, 0, 1, 2);
        m_recognizedLayout->addWidget(m_sketchTitleLabel, 1, 0);
        m_recognizedLayout->addWidget(m_diagramFrame, 2, 0, 3, 1);
        m_recognizedLayout->addWidget(m_profileFrame, 1, 1);
        m_recognizedLayout->addWidget(m_configFrame, 2, 1);
        m_recognizedLayout->addWidget(m_progressButton, 3, 1);
        m_recognizedLayout->setColumnStretch(0, 5);
        m_recognizedLayout->setColumnStretch(1, 4);
        m_recognizedLayout->setRowStretch(4, 1);
        setMinimumHeight(430);
    } else {
        m_recognizedLayout->addWidget(m_diagramFrame, 0, 0);
        m_recognizedLayout->addWidget(m_profileFrame, 1, 0);
        m_recognizedLayout->addWidget(m_configFrame, 2, 0);
        m_recognizedLayout->setColumnStretch(0, 1);
        m_recognizedLayout->setColumnStretch(1, 0);
        m_recognizedLayout->setRowStretch(4, 0);
        setMinimumHeight(300);
    }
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
                                    int contactGroups,
                                    const QString &sampleCode,
                                    const QStringList &plans)
{
    m_sampleCode = sampleCode;
    m_modelText = model;
    m_voltageText = voltage;
    m_contactGroups = qBound(1, contactGroups, 8);
    m_modelLabel->setText(m_expanded
        ? QStringLiteral("%1 · %2 · %3组转换触点")
              .arg(model, voltage).arg(m_contactGroups)
        : model);
    m_voltageLabel->setText(voltage);
    m_sketch->setCoilText(coilResistance);
    m_sketch->setContactGroups(m_contactGroups);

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
    refreshConfigurationText();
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
    m_singleStateLabel->setProperty("state", propertyValue);
    m_singleStateLabel->setText(text);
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
    refreshConfigurationText();
}

/**
 * @brief 同时启用或禁用继电器型号和测试案例选择器。
 * @param enabled true允许编辑；false用于校验、等待应答和任务执行期间锁定配置。
 */
void RelayWorkstationCard::setSelectionEnabled(bool enabled)
{
    m_configButton->setEnabled(enabled);
    m_configFrame->setProperty("locked", !enabled);
    m_configFrame->setCursor(enabled ? Qt::PointingHandCursor : Qt::ArrowCursor);
    m_configFrame->style()->unpolish(m_configFrame);
    m_configFrame->style()->polish(m_configFrame);
    m_configButton->style()->unpolish(m_configButton);
    m_configButton->style()->polish(m_configButton);
}

void RelayWorkstationCard::setSelection(const QString &model, const QString &plan)
{
    {
        const QSignalBlocker blocker(m_typeCombo);
        const int index = m_typeCombo->findText(model);
        if (index >= 0)
            m_typeCombo->setCurrentIndex(index);
    }
    {
        const QSignalBlocker blocker(m_planCombo);
        const int index = m_planCombo->findText(plan);
        if (index >= 0)
            m_planCombo->setCurrentIndex(index);
    }
    refreshConfigurationText();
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
    refreshConfigurationText();
}

/** @brief 返回当前选中的继电器型号文本。 */
QString RelayWorkstationCard::selectedModel() const
{
    return m_typeCombo->currentText();
}

void RelayWorkstationCard::refreshConfigurationText()
{
    if (!m_configModelLabel || !m_configCaseLabel)
        return;
    const QString model = m_typeCombo && !m_typeCombo->currentText().isEmpty()
        ? m_typeCombo->currentText() : QStringLiteral("未配置");
    const QString testCase = m_planCombo && !m_planCombo->currentText().isEmpty()
        ? m_planCombo->currentText() : QStringLiteral("未配置");
    m_configModelLabel->setText(model);
    m_configModelLabel->setToolTip(model);
    m_configCaseLabel->setText(testCase);
    m_configCaseLabel->setToolTip(testCase);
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

bool RelayWorkstationCard::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_configFrame && event->type() == QEvent::MouseButtonRelease
        && m_configButton->isEnabled()) {
        auto *mouseEvent = static_cast<QMouseEvent *>(event);
        if (mouseEvent->button() == Qt::LeftButton) {
            emit configurationRequested(m_slotIndex);
            return true;
        }
    }
    return QFrame::eventFilter(watched, event);
}

/**
 * @brief 动态属性变更后重刷 QSS。
 *
 * 对卡片本体与状态标签执行 unpolish/polish，使 selected/state/recognized
 * 等动态属性对应的新样式立即生效。
 */
QString RelayWorkstationCard::statusText() const
{
    return m_stateLabel->text();
}

void RelayWorkstationCard::refreshStyle()
{
    style()->unpolish(this);
    style()->polish(this);
    m_stateLabel->style()->unpolish(m_stateLabel);
    m_stateLabel->style()->polish(m_stateLabel);
    m_singleStateLabel->style()->unpolish(m_singleStateLabel);
    m_singleStateLabel->style()->polish(m_singleStateLabel);
    m_ledLabel->style()->unpolish(m_ledLabel);
    m_ledLabel->style()->polish(m_ledLabel);
    update();
    emit presentationChanged();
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
