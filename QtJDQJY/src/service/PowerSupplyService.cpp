/**
 * @file PowerSupplyService.cpp
 * @brief 程控电源串口控制服务实现。
 */
#include "PowerSupplyService.h"

#include "util/Settings.h"

#include <QRegularExpression>
#include <QSerialPort>
#include <QSerialPortInfo>
#include <QTimer>
#include <QtMath>

namespace {
const QString kRemoteCommand = QStringLiteral("SYSTem:REMote");
const QString kClearStatusCommand = QStringLiteral("*CLS");
const QString kOutputOnCommand = QStringLiteral("OUTP 1");
const QString kOutputOffCommand = QStringLiteral("OUTP 0");
const QString kSetVoltageTemplate = QStringLiteral("NORMal:VOLTage:DC %1");
const QString kQueryVoltageCommand = QStringLiteral("MEASure:VOLTage:DC?");
const QString kFallbackQueryVoltageCommand = QStringLiteral("NORMal:VOLTage:DC?");
}

PowerSupplyService::PowerSupplyService(int slot, QObject *parent)
    : QObject(parent)
    , m_serial(new QSerialPort(this))
    , m_pollTimer(new QTimer(this))
    , m_timeoutTimer(new QTimer(this))
    , m_slot(slot)
{
    m_timeoutTimer->setSingleShot(true);
    reloadSettings();

    connect(m_serial, &QSerialPort::readyRead,
            this, &PowerSupplyService::handleReadyRead);
    connect(m_serial, &QSerialPort::errorOccurred, this,
            [this](QSerialPort::SerialPortError error) {
        if (error == QSerialPort::NoError)
            return;
        const QString reason = tr("程控电源串口错误：%1").arg(m_serial->errorString());
        emit errorOccurred(reason);
        if (m_preparing) {
            cancelPreparation();
            emit preparationFailed(reason);
        }
    });
    connect(m_pollTimer, &QTimer::timeout,
            this, &PowerSupplyService::handlePollTimeout);
    connect(m_timeoutTimer, &QTimer::timeout,
            this, &PowerSupplyService::handlePreparationTimeout);
}

int PowerSupplyService::slot() const
{
    return m_slot;
}

QStringList PowerSupplyService::availablePorts() const
{
    QStringList result;
    const QList<QSerialPortInfo> ports = QSerialPortInfo::availablePorts();
    for (const QSerialPortInfo &port : ports)
        result.append(port.portName());
    return result;
}

void PowerSupplyService::reloadSettings()
{
    if (m_preparing || m_outputEnabled) {
        emit logGenerated(tr("电源设置暂不切换：当前仍在准备或输出中"));
        return;
    }
    Settings *settings = Settings::instance();
    const bool simulated = settings->value("power_supply/simulationEnabled", false).toBool();
    if (simulated != m_simulationEnabled) {
        close();
        m_simulationEnabled = simulated;
        m_useFallbackQuery = false;
        emit simulationModeChanged(simulated);
    }
    m_simulationRiseMs = qBound(0, settings->value("power_supply/simulationRiseMs", 300).toInt(), 30000);
    m_simulationScenario = settings->value("power_supply/simulationScenario", QStringLiteral("正常")).toString();
    const QString newPortName = settings->powerSupplyPortName(m_slot).trimmed();
    const qint32 newBaudRate = settings->powerSupplyBaudRate();
    const bool serialParametersChanged = newPortName != m_portName
        || newBaudRate != m_baudRate;
    if (serialParametersChanged && m_serial->isOpen() && !m_preparing)
        close();
    m_portName = newPortName;
    m_baudRate = newBaudRate;
    m_voltageToleranceV = settings->powerSupplyVoltageToleranceV();
    m_readyTimeoutMs = settings->powerSupplyReadyTimeoutMs();
    m_pollIntervalMs = settings->powerSupplyPollIntervalMs();
    m_requiredStableSamples = settings->powerSupplyStableSamples();
}

bool PowerSupplyService::open()
{
    if (m_simulationEnabled) {
        if (!m_simulationOpen) {
            m_simulationOpen = true;
            emit openedChanged(true);
            emit logGenerated(tr("[模拟电源] 已打开软件电源，不连接串口；场景：%1").arg(m_simulationScenario));
        }
        return true;
    }
    if (m_serial->isOpen())
        return true;
    if (m_portName.isEmpty()) {
        emit errorOccurred(tr("共享程控电源串口未配置"));
        return false;
    }

    m_serial->setPortName(m_portName);
    m_serial->setBaudRate(m_baudRate);
    m_serial->setDataBits(QSerialPort::Data8);
    m_serial->setParity(QSerialPort::NoParity);
    m_serial->setStopBits(QSerialPort::OneStop);
    m_serial->setFlowControl(QSerialPort::NoFlowControl);
    if (!m_serial->open(QIODevice::ReadWrite)) {
        emit errorOccurred(tr("无法打开共享程控电源串口 %1：%2")
                               .arg(m_portName, m_serial->errorString()));
        return false;
    }

    m_useFallbackQuery = false;
    m_receiveBuffer.clear();
    emit openedChanged(true);
    emit logGenerated(tr("串口已打开：%1，%2 baud，8N1")
                          .arg(m_portName).arg(m_baudRate));
    return true;
}

void PowerSupplyService::close()
{
    cancelPreparation();
    if (m_simulationOpen) {
        m_simulationOpen = false; m_outputEnabled = false;
        m_measuredVoltageV = 0.0;
        emit openedChanged(false);
        emit measuredVoltageChanged(0.0);
        return;
    }
    if (!m_serial->isOpen())
        return;
    m_serial->close();
    m_outputEnabled = false;
    emit openedChanged(false);
    emit logGenerated(tr("串口已关闭"));
}

bool PowerSupplyService::isOpen() const
{
    return m_simulationEnabled ? m_simulationOpen : m_serial->isOpen();
}

bool PowerSupplyService::prepareVoltage(double targetVoltageV)
{
    cancelPreparation();
    if (targetVoltageV < 0.0 || targetVoltageV > 300.0) {
        emit preparationFailed(tr("目标电压 %1 V 超出允许范围")
                                   .arg(targetVoltageV, 0, 'f', 3));
        return false;
    }
    if (!open()) {
        emit preparationFailed(tr("程控电源串口打开失败"));
        return false;
    }

    const QString voltageCommand = kSetVoltageTemplate.arg(targetVoltageV, 0, 'f', 3);
    if (!writeCommand(kRemoteCommand)
        || !writeCommand(kClearStatusCommand)
        || !writeCommand(voltageCommand)
        || !writeCommand(kOutputOnCommand)) {
        emit preparationFailed(tr("程控电源初始化命令发送失败"));
        return false;
    }

    m_simulationStartVoltage = m_measuredVoltageV;
    m_simulationClock.restart();
    m_targetVoltageV = targetVoltageV;
    m_stableSampleCount = 0;
    m_preparing = true;
    m_pollTimer->start(m_pollIntervalMs);
    m_timeoutTimer->start(m_readyTimeoutMs);
    emit logGenerated(tr("等待目标电压：%1 V，容差±%2 V，连续%3次合格")
                          .arg(m_targetVoltageV, 0, 'f', 3)
                          .arg(m_voltageToleranceV, 0, 'f', 3)
                          .arg(m_requiredStableSamples));
    emit preparationStarted(targetVoltageV);
    const quint64 generation = m_preparationGeneration;
    QTimer::singleShot(50, this, [this, generation] {
        if (generation == m_preparationGeneration) handlePollTimeout();
    });
    return true;
}

void PowerSupplyService::cancelPreparation()
{
    ++m_preparationGeneration;
    m_pollTimer->stop();
    m_timeoutTimer->stop();
    m_stableSampleCount = 0;
    m_preparing = false;
}

bool PowerSupplyService::disableOutput()
{
    cancelPreparation();
    const bool disabled = isOpen() && writeCommand(kOutputOffCommand);
    if (disabled) reloadSettings();
    return disabled;
}

double PowerSupplyService::measuredVoltage() const
{
    return m_measuredVoltageV;
}

bool PowerSupplyService::writeCommand(const QString &command)
{
    if (!isOpen()) return false;
    if (m_simulationEnabled) {
        if (command == kOutputOnCommand) m_outputEnabled = true;
        if (command == kOutputOffCommand) {
            m_outputEnabled = false; m_measuredVoltageV = 0.0;
            emit measuredVoltageChanged(0.0);
        }
        emit logGenerated(tr("[模拟电源] 上位机 → 电源 | %1").arg(command));
        return true;
    }
    QByteArray payload = command.toUtf8();
    payload.append('\n');
    if (m_serial->write(payload) != payload.size()) {
        emit errorOccurred(tr("程控电源命令写入失败：%1").arg(m_serial->errorString()));
        return false;
    }
    if (command == kOutputOnCommand) m_outputEnabled = true;
    if (command == kOutputOffCommand) m_outputEnabled = false;
    emit logGenerated(tr("上位机 → 电源 | %1").arg(command));
    return true;
}

bool PowerSupplyService::queryVoltage()
{
    if (m_simulationEnabled) {
        if (!m_simulationOpen) return false;
        if (m_simulationScenario == QStringLiteral("通信中断")) {
            m_simulationOpen = false; m_outputEnabled = false;
            emit openedChanged(false);
            emit errorOccurred(tr("[模拟电源] 注入通信中断"));
            return false;
        }
        const double ratio = m_simulationRiseMs > 0
            ? qBound(0.0, double(m_simulationClock.elapsed()) / m_simulationRiseMs, 1.0) : 1.0;
        const double voltage = !m_outputEnabled ? 0.0
            : m_simulationScenario == QStringLiteral("不到压") ? m_targetVoltageV + qMax(1.0, m_voltageToleranceV * 2)
            : m_simulationStartVoltage + (m_targetVoltageV - m_simulationStartVoltage) * ratio;
        // Use the same parser, tolerance check and stable-sample counter as serial responses.
        handleResponseLine(QString::number(voltage, 'f', 6));
        return true;
    }
    return writeCommand(m_useFallbackQuery
                            ? kFallbackQueryVoltageCommand
                            : kQueryVoltageCommand);
}

void PowerSupplyService::handleReadyRead()
{
    m_receiveBuffer.append(m_serial->readAll());
    while (true) {
        const qsizetype lfIndex = m_receiveBuffer.indexOf('\n');
        if (lfIndex < 0)
            break;
        const QByteArray rawLine = m_receiveBuffer.left(lfIndex);
        m_receiveBuffer.remove(0, lfIndex + 1);
        handleResponseLine(QString::fromUtf8(rawLine).trimmed());
    }
}

void PowerSupplyService::handleResponseLine(const QString &line)
{
    if (line.isEmpty())
        return;
    emit logGenerated(tr("电源 → 上位机 | %1").arg(line));

    // 参考旧项目兼容逻辑：部分电源不支持MEASure查询，会返回SCPI错误。
    // 首次遇到错误时切换为NORMal设定值查询，避免把错误码误解析成电压。
    static const QRegularExpression scpiErrorQueueExpression(
        QStringLiteral("^\\s*(-?\\d+)\\s*,"));
    const QRegularExpressionMatch errorQueueMatch =
        scpiErrorQueueExpression.match(line);
    const bool isScpiError = line.contains(QStringLiteral("SCPI"), Qt::CaseInsensitive)
        || line.contains(QStringLiteral("error"), Qt::CaseInsensitive)
        || line.contains(QStringLiteral("错误"))
        || (errorQueueMatch.hasMatch()
            && errorQueueMatch.captured(1).toInt() != 0);
    if (isScpiError) {
        if (!m_useFallbackQuery) {
            m_useFallbackQuery = true;
            emit logGenerated(tr("主读压命令不受支持，切换为%1")
                                  .arg(kFallbackQueryVoltageCommand));
            queryVoltage();
        } else {
            emit errorOccurred(tr("程控电源返回SCPI错误：%1").arg(line));
        }
        return;
    }

    double voltageV = 0.0;
    if (!tryParseVoltage(line, &voltageV))
        return;
    m_measuredVoltageV = voltageV;
    emit measuredVoltageChanged(voltageV);
    if (!m_preparing)
        return;

    // 十进制边界如10.050-10.000可能略大于0.05，避免边界合格值被浮点误差拒绝。
    if (qAbs(voltageV - m_targetVoltageV) <= m_voltageToleranceV + 1e-9)
        ++m_stableSampleCount;
    else
        m_stableSampleCount = 0;

    if (m_stableSampleCount < m_requiredStableSamples)
        return;
    const double targetVoltageV = m_targetVoltageV;
    cancelPreparation();
    emit logGenerated(tr("目标电压已稳定：设定%1 V，实测%2 V")
                          .arg(targetVoltageV, 0, 'f', 3)
                          .arg(voltageV, 0, 'f', 3));
    emit voltageReady(targetVoltageV, voltageV);
}

void PowerSupplyService::handlePollTimeout()
{
    if (m_preparing && !queryVoltage()) {
        cancelPreparation();
        emit preparationFailed(tr("程控电源实测电压查询失败"));
    }
}

void PowerSupplyService::handlePreparationTimeout()
{
    if (!m_preparing)
        return;
    const QString reason = tr("等待程控电源到达%1 V超时，最近实测%2 V")
                               .arg(m_targetVoltageV, 0, 'f', 3)
                               .arg(m_measuredVoltageV, 0, 'f', 3);
    cancelPreparation();
    emit preparationFailed(reason);
}

bool PowerSupplyService::tryParseVoltage(const QString &line, double *voltageV)
{
    if (voltageV == nullptr)
        return false;
    static const QRegularExpression numberExpression(
        QStringLiteral("[-+]?(?:\\d+(?:\\.\\d*)?|\\.\\d+)(?:[eE][-+]?\\d+)?"));
    const QRegularExpressionMatch match = numberExpression.match(line);
    if (!match.hasMatch())
        return false;
    bool ok = false;
    const double parsed = match.captured(0).toDouble(&ok);
    if (!ok || !qIsFinite(parsed))
        return false;
    *voltageV = parsed;
    return true;
}
