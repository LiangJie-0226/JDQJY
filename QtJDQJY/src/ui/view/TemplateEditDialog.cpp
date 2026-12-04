/**
 * @file TemplateEditDialog.cpp
 * @brief TemplateEditDialog 实现：三标签页表单 + 子表 / 案例联动持久化。
 *
 * Author : LiangJie
 * Created: 2026-04-29
 * Updated: 2026-05-06
 */
#include "TemplateEditDialog.h"
#include <QStringList>
#include <QJSValue>
#include <QQuickItem>
#include <algorithm>
#include <cmath>
#include "model/RelayTemplate.h"
#include "model/TemplateItem.h"
#include "model/TemplateItemConfig.h"
#include "model/TestCase.h"
#include "service/TemplateService.h"

#include <QMap>
#include <QHash>
#include <QSet>
#include <QPair>

// ───────────────────────────────────────────────────────────────────────────
// 测试指标元数据（按 bit 索引，用于 UI 显示范围/分辨率/精度）
// ───────────────────────────────────────────────────────────────────────────
struct TestItemDef {
    int   bit;
    const char *code;
    const char *name;
    const char *unit;
    const char *range;
    const char *resolution;
    const char *accuracy;
};

static const TestItemDef TEST_ITEMS[12] = {
    {0, "COIL_POWER",      "线圈功率",   "W",  "0.05 ~ 6 W",     "0.001 W",  "±0.01 W"},
    {1, "COIL_IMPEDANCE",  "线圈阻抗",   "Ω",  "0.01 Ω ~ 20 MΩ", "0.01 Ω",   "±0.1 Ω"},
    {2, "PICKUP_VOLTAGE",  "吸合电压",   "V",  "±20% 额定",       "0.001 V",  "±0.01 V"},
    {3, "HOLD_VOLTAGE",    "保持电压",   "V",  "±20% 额定",       "0.001 V",  "±0.01 V"},
    {4, "RELEASE_VOLTAGE", "释放电压",   "V",  "±20% 额定",       "0.001 V",  "±0.01 V"},
    {5, "CONTACT_RESIST",  "接触电阻",   "mΩ", "1 ~ 500 mΩ",     "0.1 mΩ",   "±0.5 mΩ"},
    {6, "PICKUP_TIME",     "吸合时间",   "ms", "1 ~ 10 ms",      "0.001 ms", "±0.01 ms"},
    {7, "RELEASE_TIME",    "释放时间",   "ms", "1 ~ 10 ms",      "0.001 ms", "±0.01 ms"},
    {8,  "PICKUP_BOUNCE_TIME",  "吸合回跳时间", "ms", "0 ~ 10 ms", "0.001 ms", "±0.01 ms"},
    {9,  "PICKUP_BREAK_TIME",   "吸合断开时间", "ms", "0 ~ 20 ms", "0.001 ms", "±0.01 ms"},
    {10, "RELEASE_BREAK_TIME",  "释放断开时间", "ms", "0 ~ 20 ms", "0.001 ms", "±0.01 ms"},
    {11, "RELEASE_BOUNCE_TIME", "释放回跳时间", "ms", "0 ~ 10 ms", "0.001 ms", "±0.01 ms"},
};
static const int DEFAULT_REQUIRED = 0x35;   // bits 0,2,4,5

static const TestItemDef *findTestItemDef(int bit)
{
    if (bit >= 0 && bit < 12) return &TEST_ITEMS[bit];
    return nullptr;
}

TemplateEditDialog::TemplateEditDialog(const RelayTemplate *initial,
                                       TemplateService *service,
                                       QQuickItem *editor,
                                       QObject *parent)
    : QObject(parent), m_editor(editor), m_svc(service)
{
    buildUi(initial);
}

bool TemplateEditDialog::isReady() const
{
    return m_basic && m_items && m_cases;
}

void TemplateEditDialog::buildUi(const RelayTemplate *initial)
{
    if (!m_editor)
        return;
    m_basic = m_editor->findChild<QQuickItem *>("modelBasics");
    m_items = m_editor->findChild<QQuickItem *>("modelMetrics");
    m_cases = m_editor->findChild<QQuickItem *>("modelCases");
    if (!isReady())
        return;
    buildTabBasic(initial);
    buildTabItems(initial);
    buildTabCases(initial);
    connect(m_editor, SIGNAL(sectionChanged(int)), this, SLOT(changeSection(int)));
    connect(m_editor, SIGNAL(saveRequested()), this, SLOT(saveEditor()));
    connect(m_editor, SIGNAL(cancelRequested()), this, SIGNAL(cancelled()));
}

void TemplateEditDialog::changeSection(int index)
{
    if (index == 2)
        showCaseMetrics(m_currentMetricCaseId);
}

void TemplateEditDialog::saveEditor()
{
    const auto warn = [this](const QString &message) {
        m_editor->setProperty("feedback", message);
    };
    auto *basic = m_basic;
    if (!basic || basic->property("code").toString().trimmed().isEmpty()) {
        warn(tr("型号编码不能为空。"));
        return;
    }
    if (basic->property("voltageType").toString().isEmpty()) {
        warn(tr("请选择电压类型。"));
        return;
    }
    if (!basic->property("numericValid").toBool()) {
        warn(tr("请填写有效的额定电压和额定电流。"));
        return;
    }
    // 保存时直接读取输入框，覆盖仍在编辑或未及时传到控制器的值。
    QVariant currentEdits;
    if (!m_items || !QMetaObject::invokeMethod(m_items, "currentEdits", Q_RETURN_ARG(QVariant, currentEdits))) {
        warn(tr("无法读取测试项目，请重新打开编辑界面。"));
        return;
    }
    const auto edits = currentEdits.metaType() == QMetaType::fromType<QJSValue>()
        ? currentEdits.value<QJSValue>().toVariant().toList() : currentEdits.toList();
    if (edits.size() != m_metricRows.size()) {
        warn(tr("测试项目尚未加载完成，请稍后再保存。"));
        return;
    }
    for (const auto &entry : edits) {
        const auto row = entry.toMap();
        editMetric(row.value("index", -1).toInt(), row.value("enabled").toBool(),
                   row.value("required").toBool(), row.value("minimum").toString(),
                   row.value("maximum").toString());
    }
    for (const auto &entry : m_metricRows) {
        const auto row = entry.toMap();
        const QString lower = row.value("minimum").toString();
        const QString upper = row.value("maximum").toString();
        bool lowerValid = false;
        bool upperValid = false;
        const double minimum = lower.toDouble(&lowerValid);
        const double maximum = upper.toDouble(&upperValid);
        if ((!lower.isEmpty() && (!lowerValid || !std::isfinite(minimum)))
            || (!upper.isEmpty() && (!upperValid || !std::isfinite(maximum)))
            || (lowerValid && upperValid && minimum > maximum)) {
            warn(tr("请检查「%1」的上下限。").arg(row.value("label").toString()));
            return;
        }
    }
    QString metricError;
    if (!validateCaseMetrics(&metricError)) {
        warn(metricError);
        return;
    }
    emit saved();
}

// ───────────────────────────────────────────────────────────────────────────
// 标签页①：基本信息 + 阈值
// ───────────────────────────────────────────────────────────────────────────
void TemplateEditDialog::buildTabBasic(const RelayTemplate *initial)
{
    const QVariantMap fields{
        {"code", initial ? initial->code() : QString()},
        {"modelName", initial ? initial->modelName() : QString()},
        {"initialVoltageType", initial ? initial->voltageType() : QStringLiteral("DC24V")},
        {"contacts", initial ? initial->contactGroups() : 4},
        {"initialRatedVoltage", initial ? initial->ratedVoltage() : 24.0},
        {"initialRatedCurrent", initial ? initial->ratedCurrent() : 0.0},
        {"manufacturer", initial ? initial->manufacturer() : QString()},
        {"active", !initial || initial->recordStatus() == RecordStatus::Active},
        {"notes", initial ? initial->notes() : QString()}
    };
    for (auto it = fields.cbegin(); it != fields.cend(); ++it)
        m_basic->setProperty(it.key().toUtf8().constData(), it.value());
}

// ───────────────────────────────────────────────────────────────────────────
// 标签页②：测试项目（动态行数，从 template_item 基础表选择）
// ───────────────────────────────────────────────────────────────────────────
void TemplateEditDialog::buildTabItems(const RelayTemplate *initial)
{
    const auto serialize = [](int definitionId, int bit, const QString &channel, const QString &name,
                             const QString &unit, bool enabled, bool required,
                             const QString &minimum, const QString &maximum) {
        const auto *meta = findTestItemDef(bit);
        return QVariantMap{
            {"definitionId", definitionId}, {"bit", bit}, {"channel", channel}, {"name", name}, {"unit", unit},
            {"label", channel.isEmpty() ? name : name + QStringLiteral(" (") + channel + QStringLiteral(")")},
            {"range", meta ? QString::fromUtf8(meta->range) : QString()},
            {"precision", meta ? QStringLiteral("%1 / %2").arg(QString::fromUtf8(meta->resolution),
                                                             QString::fromUtf8(meta->accuracy)) : QString()},
            {"enabledMetric", enabled}, {"requiredMetric", required}, {"minimum", minimum}, {"maximum", maximum}
        };
    };
    const auto definitions = m_svc ? m_svc->itemDefs(this) : QList<TemplateItem *>{};
    for (const auto *definition : definitions) {
        const int bit = definition->itemBit();
        const QStringList channels = bit == 5 ? QStringList{"NC", "NO"} : QStringList{QString()};
        for (const auto &channel : channels) {
            m_metricDefinitions.append(serialize(definition->id(), bit, channel, definition->itemName(),
                definition->unit(), true, false,
                definition->hasMin() ? QString::number(definition->stdMin(), 'g', 16) : QString(),
                definition->hasMax() ? QString::number(definition->stdMax(), 'g', 16) : QString()));
        }
    }
    const auto existing = initial && m_svc ? m_svc->templateItemConfigs(initial->id(), this)
                                           : QList<TemplateItemConfig *>{};
    for (const auto *item : existing) {
        m_metricRows.append(serialize(item->defId(), item->itemBit(), item->channel(), item->itemName(),
            item->unit(), item->enabled(), item->required(),
            item->hasMin() ? QString::number(item->stdMin(), 'g', 16) : QString(),
            item->hasMax() ? QString::number(item->stdMax(), 'g', 16) : QString()));
    }
    if (m_metricRows.isEmpty()) {
        for (const auto &entry : m_metricDefinitions) {
            auto row = entry.toMap();
            row["requiredMetric"] = bool(DEFAULT_REQUIRED & (1 << row.value("bit").toInt()));
            m_metricRows.append(row);
        }
    }
    if (auto *page = m_items) {
        connect(page, SIGNAL(addRequested(int)), this, SLOT(addMetric(int)));
        connect(page, SIGNAL(removeRequested(int)), this, SLOT(removeMetric(int)));
        connect(page, SIGNAL(rowEdited(int,bool,bool,QString,QString)),
                this, SLOT(editMetric(int,bool,bool,QString,QString)));
    }
    refreshMetricRows();
}

void TemplateEditDialog::refreshMetricRows()
{
    auto *page = m_items;
    if (!page)
        return;
    QVariantList candidates;
    for (int index = 0; index < m_metricDefinitions.size(); ++index) {
        auto candidate = m_metricDefinitions.at(index).toMap();
        const bool exists = std::any_of(m_metricRows.cbegin(), m_metricRows.cend(), [&candidate](const auto &entry) {
            const auto row = entry.toMap();
            return row.value("bit") == candidate.value("bit") && row.value("channel") == candidate.value("channel");
        });
        if (!exists) {
            candidate.insert("definitionIndex", index);
            candidates.append(candidate);
        }
    }
    page->setProperty("rows", m_metricRows);
    page->setProperty("candidates", candidates);
}

void TemplateEditDialog::addMetric(int index)
{
    if (index < 0 || index >= m_metricDefinitions.size())
        return;
    const auto candidate = m_metricDefinitions.at(index).toMap();
    for (const auto &entry : m_metricRows) {
        const auto row = entry.toMap();
        if (row.value("bit") == candidate.value("bit") && row.value("channel") == candidate.value("channel"))
            return;
    }
    m_metricRows.append(candidate);
    refreshMetricRows();
}

void TemplateEditDialog::removeMetric(int row)
{
    if (row >= 0 && row < m_metricRows.size()) {
        m_metricRows.removeAt(row);
        refreshMetricRows();
    }
}

void TemplateEditDialog::editMetric(int index, bool enabled, bool required,
                                   const QString &minimum, const QString &maximum)
{
    if (index < 0 || index >= m_metricRows.size())
        return;
    auto row = m_metricRows.at(index).toMap();
    row["enabledMetric"] = enabled;
    row["requiredMetric"] = enabled && required;
    row["minimum"] = minimum.trimmed();
    row["maximum"] = maximum.trimmed();
    m_metricRows[index] = row;
}

void TemplateEditDialog::buildTabCases(const RelayTemplate *initial)
{
    if (m_svc) {
        const auto all = m_svc->allTestCases(this);
        const auto linked = initial && initial->id() >= 0 ? m_svc->linkedCaseIds(initial->id()) : QList<int>{};
        for (const auto *item : all) {
            m_caseNames.insert(item->id(), QStringLiteral("%1 · v%2").arg(item->name(), item->version()));
            if (linked.contains(item->id()))
                m_caseMetrics.insert(item->id(), m_svc->caseMetricSelections(initial->id(), item->id()));
        }
        qDeleteAll(all);
    }
    if (auto *page = m_cases) {
        connect(page, SIGNAL(linkChanged(int,bool)), this, SLOT(changeCaseLink(int,bool)));
        connect(page, SIGNAL(caseSelected(int)), this, SLOT(showCaseMetrics(int)));
        connect(page, SIGNAL(metricChanged(int,bool)), this, SLOT(changeCaseMetric(int,bool)));
    }
    showCaseMetrics(m_caseMetrics.isEmpty() ? -1 : m_caseMetrics.firstKey());
}

void TemplateEditDialog::changeCaseLink(int caseId, bool linked)
{
    if (!m_caseNames.contains(caseId))
        return;
    if (linked && !m_caseMetrics.contains(caseId))
        m_caseMetrics.insert(caseId, {});
    else if (!linked)
        m_caseMetrics.remove(caseId);
    showCaseMetrics(linked ? caseId : (m_caseMetrics.isEmpty() ? -1 : m_caseMetrics.firstKey()));
}

void TemplateEditDialog::changeCaseMetric(int bit, bool checked)
{
    auto it = m_caseMetrics.find(m_currentMetricCaseId);
    if (it == m_caseMetrics.end())
        return;
    auto &selected = it.value();
    selected.removeIf([bit](const auto &metric) { return metric.itemBit == bit; });
    if (checked) {
        for (const auto &metric : availableCaseMetrics()) {
            if (metric.itemBit == bit)
                selected.append(metric);
        }
    }
    showCaseMetrics(m_currentMetricCaseId);
}

QList<TemplateCaseMetricSelection> TemplateEditDialog::availableCaseMetrics() const
{
    QList<TemplateCaseMetricSelection> result;
    for (const auto &entry : m_metricRows) {
        const auto row = entry.toMap();
        if (!row.value("enabledMetric").toBool())
            continue;
        TemplateCaseMetricSelection selection;
        selection.itemBit = row.value("bit").toInt();
        selection.channel = row.value("channel").toString().trimmed().toUpper();
        selection.name = row.value("name").toString();
        result.append(selection);
    }
    return result;
}

void TemplateEditDialog::showCaseMetrics(int caseId)
{
    m_currentMetricCaseId = m_caseMetrics.contains(caseId) ? caseId : -1;
    auto *page = m_cases;
    if (!page)
        return;
    QVariantList links;
    QVariantList candidates;
    for (auto it = m_caseNames.cbegin(); it != m_caseNames.cend(); ++it) {
        QVariantMap option{{"caseId", it.key()}, {"label", it.value()}};
        const auto selections = m_caseMetrics.constFind(it.key());
        if (selections == m_caseMetrics.cend()) {
            candidates.append(option);
            continue;
        }
        // 读取当前型号与案例的关联，保留同一指标下单独配置的触点通道。
        QStringList labels;
        QSet<int> metricBits;
        for (const auto &metric : selections.value()) {
            metricBits.insert(metric.itemBit);
            labels.append(metric.channel.isEmpty() ? metric.name
                : QStringLiteral("%1（%2）").arg(metric.name, metric.channel));
        }
        labels.removeDuplicates();
        option.insert("metricLabels", labels);
        option.insert("metricCount", metricBits.size());
        links.append(option);
    }
    QVariantList metrics;
    QMap<int, QString> names;
    QSet<int> checked;
    for (const auto &metric : availableCaseMetrics())
        names.insert(metric.itemBit, metric.name);
    for (const auto &selection : m_caseMetrics.value(m_currentMetricCaseId))
        checked.insert(selection.itemBit);
    if (m_currentMetricCaseId > 0) {
        for (auto it = names.cbegin(); it != names.cend(); ++it)
            metrics.append(QVariantMap{{"bit", it.key()}, {"label", it.value()}, {"selected", checked.contains(it.key())}});
    }
    page->setProperty("linkedCases", links);
    page->setProperty("availableCases", candidates);
    page->setProperty("selectedCase", m_currentMetricCaseId);
    page->setProperty("metricRows", metrics);
}

bool TemplateEditDialog::validateCaseMetrics(QString *message)
{
    const auto available = availableCaseMetrics();
    for (auto it = m_caseMetrics.cbegin(); it != m_caseMetrics.cend(); ++it) {
        bool hasAvailableSelection = false;
        for (const auto &selected : it.value()) {
            for (const auto &candidate : available) {
                if (selected.itemBit == candidate.itemBit
                    && selected.channel == candidate.channel) {
                    hasAvailableSelection = true;
                    break;
                }
            }
            if (hasAvailableSelection) break;
        }
        if (!hasAvailableSelection) {
            if (message) {
                *message = QString("请为关联案例「%1」至少选择一个已启用的测试指标。")
                               .arg(m_caseNames.value(it.key()));
            }
            return false;
        }
    }
    return true;
}

// ───────────────────────────────────────────────────────────────────────────
// 位掩码聚合
// ───────────────────────────────────────────────────────────────────────────
void TemplateEditDialog::fillTo(RelayTemplate *t) const
{
    const auto *basic = m_basic;
    if (!t || !basic)
        return;
    const QString voltageType = basic->property("voltageType").toString();
    t->setCode(basic->property("code").toString().trimmed());
    t->setModelName(basic->property("modelName").toString().trimmed());
    t->setVoltageType(voltageType);
    t->setCoilVoltage(voltageType);
    t->setContactGroups(basic->property("contacts").toInt());
    t->setRatedVoltage(basic->property("ratedVoltage").toDouble());
    t->setRatedCurrent(basic->property("ratedCurrent").toDouble());
    t->setManufacturer(basic->property("manufacturer").toString().trimmed());
    t->setStatus(basic->property("active").toBool() ? QStringLiteral("ACTIVE") : QStringLiteral("INACTIVE"));
    t->setNotes(basic->property("notes").toString());
}

bool TemplateEditDialog::saveConfiguration(TemplateService *service, RelayTemplate *model,
                                           bool creating, QString *error)
{
    if (!service || !model)
        return false;

    // ── 1. 收集指标配置 ──────────────────────────────────────────
    QList<TemplateItemConfig*> items;
    for (const auto &entry : m_metricRows) {
        const auto row = entry.toMap();
        auto *item = new TemplateItemConfig;
        item->setDefId(row.value("definitionId").toInt());
        item->setItemBit(row.value("bit").toInt());
        item->setChannel(row.value("channel").toString());
        item->setUnit(row.value("unit").toString());
        item->setItemName(row.value("name").toString());
        item->setEnabled(row.value("enabledMetric").toBool());
        item->setRequired(row.value("requiredMetric").toBool());
        bool valid = false;
        const double minimum = row.value("minimum").toString().toDouble(&valid);
        if (valid)
            item->setStdMin(minimum);
        const double maximum = row.value("maximum").toString().toDouble(&valid);
        if (valid)
            item->setStdMax(maximum);
        items.append(item);
    }
    QMap<int, QList<TemplateCaseMetricSelection>> cases;
    const auto available = availableCaseMetrics();
    for (int caseId : m_caseMetrics.keys()) {
        QList<TemplateCaseMetricSelection> normalized;
        for (const auto &selected : m_caseMetrics.value(caseId)) {
            for (const auto &candidate : available) {
                if (selected.itemBit == candidate.itemBit
                    && selected.channel == candidate.channel) {
                    normalized << candidate;
                    break;
                }
            }
        }
        cases.insert(caseId, normalized);
    }
    const bool stored = service->saveConfiguration(model, creating, items, cases, error);
    qDeleteAll(items);
    return stored;
}
