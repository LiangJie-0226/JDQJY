/** @file TestCaseView.cpp @brief 案例列表、查询及 XML 文件操作。 */
#include "TestCaseView.h"
#include "model/TestCase.h"
#include "service/RelayTestProfileService.h"
#include "service/TestCaseService.h"
#include "service/TestCaseXmlCodec.h"

#include <QDir>
#include <QJSValue>
#include <QUuid>
#include <QDomDocument>
#include <QFile>
#include <QFileInfo>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSaveFile>
#include <algorithm>
#include <memory>

namespace {
const QStringList voltageFields = {
    QStringLiteral("ratedVoltageMv"), QStringLiteral("cycleCount"), QStringLiteral("cycleDelayMs"),
    QStringLiteral("startVoltageMv"), QStringLiteral("maxVoltageMv"), QStringLiteral("stepVoltageMv")
};

QString ruleMode(const QDomDocument &doc)
{
    return doc.documentElement().firstChildElement(QStringLiteral("RelayTestRule"))
        .attribute(QStringLiteral("mode"), QStringLiteral("RATED"));
}

QVariantMap executionDraft(const QDomDocument &doc)
{
    QVariantMap draft{{"mode", ruleMode(doc)}};
    const auto rule = doc.documentElement().firstChildElement(QStringLiteral("RelayTestRule"));
    for (const auto &field : voltageFields) {
        if (rule.hasAttribute(field))
            draft.insert(field, rule.attribute(field));
    }
    return draft;
}
}

TestCaseView::TestCaseView(TestCaseService *svc, QQuickItem *page, QObject *parent)
    : QObject(parent), m_svc(svc)
{
    m_view = page;
    if (auto *page = m_view) {
        connect(page, SIGNAL(searchRequested()), this, SLOT(search()));
        connect(page, SIGNAL(pageRequested(int)), this, SLOT(changePage(int)));
        connect(page, SIGNAL(saveEditRequested(int)), this, SLOT(editCase(int)));
        connect(page, SIGNAL(deleteConfirmed(int)), this, SLOT(deleteCase(int)));
        connect(page, SIGNAL(exportRequested(int,QUrl)), this, SLOT(exportXml(int,QUrl)));
        connect(page, SIGNAL(importRequested(int,QUrl)), this, SLOT(importXml(int,QUrl)));
    }
    if (m_svc)
        connect(m_svc, &TestCaseService::testCasesChanged, this, &TestCaseView::reload);
    reload();
}

void TestCaseView::reload()
{
    auto *page = m_view;
    if (!page || !m_svc)
        return;
    const QString keyword = page->property("appliedKeyword").toString();
    const int count = m_svc->totalCountFiltered(QString(), -1);
    const auto cases = count > 0 ? m_svc->pageFiltered(QString(), -1, 1, count, this)
                                 : QList<TestCase *>{};
    const QDir documents(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
    QVariantList rows;
    for (const auto *tc : cases) {
        if (!(tc->name() + QLatin1Char(' ') + tc->description()).contains(keyword))
            continue;
        RelayCaseRule rule;
        RelayWorkflow workflow;
        QString scope;
        const QString xml = TestCaseService::loadXmlFile(tc->xmlPath());
        QDomDocument doc;
        const bool hasXml = !xml.isEmpty() && doc.setContent(xml);
        auto header = doc.documentElement().firstChildElement(QStringLiteral("Header"));
        if (!header.isNull() && header.attribute(QStringLiteral("scope")).trimmed().isEmpty())
            header.setAttribute(QStringLiteral("scope"), QStringLiteral("draft"));
        const bool hasRule = hasXml
            && RelayTestProfileService::parseCaseDefinition(doc.toString(), &scope, &rule, &workflow, nullptr);
        QString mode;
        QVariantList parameters;
        if (hasRule) {
            const auto addParameter = [&parameters](const QString &label, const QString &value) {
                parameters.append(QVariantMap{{"label", label}, {"value", value}});
            };
            switch (rule.mode) {
            case RelayCaseRule::Mode::Rated:
                mode = tr("额定电压综合测试");
                addParameter(tr("额定电压"), tr("%1 mV").arg(rule.ratedVoltageMv));
                break;
            case RelayCaseRule::Mode::Aging:
                mode = tr("老化测试");
                addParameter(tr("额定电压"), tr("%1 mV").arg(rule.ratedVoltageMv));
                addParameter(tr("轮次"), tr("%1 轮").arg(rule.cycleCount));
                addParameter(tr("轮间隔"), tr("%1 ms").arg(rule.cycleDelayMs));
                break;
            case RelayCaseRule::Mode::StepUp:
                mode = tr("步进升压测试");
                addParameter(tr("起始电压"), tr("%1 mV").arg(rule.startVoltageMv));
                addParameter(tr("最高电压"), tr("%1 mV").arg(rule.maxVoltageMv));
                addParameter(tr("步长"), tr("%1 mV").arg(rule.stepVoltageMv));
                break;
            }
        }
        QString fileName = tc->name().trimmed();
        fileName.replace(QRegularExpression(QStringLiteral(R"([<>:"/\\|?*])")), QStringLiteral("_"));
        fileName = fileName.isEmpty() ? QStringLiteral("case-%1.xml").arg(tc->id())
                                      : fileName + QStringLiteral(".xml");
        rows.append(QVariantMap{
            {"caseId", tc->id()}, {"name", tc->name()}, {"version", tc->version()},
            {"description", tc->description()}, {"scope", tc->scope()},
            {"enabledCase", tc->status() == 1}, {"fileName", tc->fileName()},
            {"executionMode", mode}, {"executionParameters", parameters},
            {"executionDraft", executionDraft(doc)},
            {"suggestedFile", QUrl::fromLocalFile(documents.filePath(fileName))}
        });
    }
    qDeleteAll(cases);
    page->setProperty("cases", rows);
    page->setProperty("totalCount", rows.size());
}

void TestCaseView::feedback(const QString &message)
{
    if (auto *page = m_view)
        page->setProperty("feedback", message);
}

void TestCaseView::search()
{
    feedback(QString());
    reload();
}

void TestCaseView::changePage(int page)
{
    m_page = page;
    reload();
}

void TestCaseView::editCase(int id)
{
    auto *editor = m_view ? m_view->findChild<QQuickItem *>(QStringLiteral("inlineCaseEditor")) : nullptr;
    if (!m_svc || !editor || !m_view->property("editing").toBool())
        return;
    const auto showError = [editor](const QString &error) { editor->setProperty("errorText", error); };
    std::unique_ptr<TestCase> tc(id < 0 ? new TestCase : m_svc->getTestCase(id, nullptr));
    if (!tc) {
        showError(tr("无法读取该案例。"));
        return;
    }
    const QString name = editor->property("caseName").toString().trimmed();
    const QString version = editor->property("version").toString().trimmed();
    if (name.isEmpty() || version.isEmpty()) {
        showError(tr("请填写案例名称和版本。"));
        return;
    }
    tc->setName(name);
    tc->setVersion(version);
    tc->setDescription(editor->property("description").toString().trimmed());
    tc->setScope(editor->property("scope").toString().trimmed());
    tc->setStatus(editor->property("enabledCase").toBool() ? 1 : 0);
    const int count = m_svc->totalCountFiltered(name, -1);
    const auto matches = count > 0 ? m_svc->pageFiltered(name, -1, 1, count, this)
                                   : QList<TestCase *>{};
    const bool duplicate = std::any_of(matches.cbegin(), matches.cend(), [&](const TestCase *other) {
        return other->id() != id && other->name() == name && other->version() == version;
    });
    qDeleteAll(matches);
    if (duplicate) {
        showError(tr("已存在相同名称和版本的案例。"));
        return;
    }

    const QVariant value = editor->property("executionDraft");
    const QVariantMap draft = value.metaType() == QMetaType::fromType<QJSValue>()
        ? value.value<QJSValue>().toVariant().toMap() : value.toMap();
    const QString mode = draft.value(QStringLiteral("mode")).toString();
    const bool aging = mode == QStringLiteral("AGING");
    const bool stepUp = mode == QStringLiteral("STEP_UP");
    const QStringList fields = stepUp ? voltageFields.mid(3) : voltageFields.mid(0, aging ? 3 : 1);
    QDomDocument doc;
    const QString pendingXml = m_view->property("pendingXml").toString();
    const bool clearXml = m_view->property("clearXml").toBool();
    const QString source = clearXml ? QString() : pendingXml.isEmpty()
        ? TestCaseService::loadXmlFile(tc->xmlPath()) : pendingXml;
    if (source.isEmpty() || !doc.setContent(source) || ruleMode(doc) != mode) {
        const QString templateName = stepUp ? QStringLiteral("step-up")
            : aging ? QStringLiteral("aging") : QStringLiteral("rated");
        const QString templateXml = TestCaseService::loadXmlFile(
            QStringLiteral("testcases/DC24V-4CO-%1.xml").arg(templateName));
        if (!doc.setContent(templateXml)) {
            showError(tr("无法读取执行模式的 XML 模板。"));
            return;
        }
    }

    const auto root = doc.documentElement();
    const auto ensureElement = [&doc, root](const QString &tag) {
        auto element = root.firstChildElement(tag);
        if (element.isNull()) {
            element = doc.createElement(tag);
            auto parent = root;
            parent.appendChild(element);
        }
        return element;
    };
    auto header = ensureElement(QStringLiteral("Header"));
    header.setAttribute(QStringLiteral("name"), name);
    header.setAttribute(QStringLiteral("tcVersion"), version);
    header.setAttribute(QStringLiteral("desc"), tc->description());
    header.setAttribute(QStringLiteral("scope"), tc->scope());

    auto rule = ensureElement(QStringLiteral("RelayTestRule"));
    rule.setAttribute(QStringLiteral("mode"), mode);
    for (const auto &field : voltageFields)
        rule.removeAttribute(field);
    for (const auto &field : fields) {
        const int minimum = field == QStringLiteral("startVoltageMv") || field == QStringLiteral("cycleDelayMs") ? 0 : 1;
        const int maximum = field == QStringLiteral("cycleCount") ? 65535
            : field == QStringLiteral("cycleDelayMs") ? 120000 : 60000;
        bool number = false;
        const int parameter = draft.value(field).toInt(&number);
        if (!number || parameter < minimum || parameter > maximum) {
            showError(tr("请检查执行参数，填写允许范围内的整数。"));
            return;
        }
        rule.setAttribute(field, parameter);
    }

    QString error;
    RelayCaseRule parsedRule;
    RelayWorkflow workflow;
    // 空范围可以保存为待配置案例，执行时仍由原有规则检查适配型号。
    QString parsedScope;
    if (tc->scope().isEmpty())
        header.setAttribute(QStringLiteral("scope"), QStringLiteral("draft"));
    const bool valid = RelayTestProfileService::parseCaseDefinition(doc.toString(), &parsedScope, &parsedRule, &workflow, &error);
    header.setAttribute(QStringLiteral("scope"), tc->scope());
    if (!valid) {
        showError(error);
        return;
    }
    // 每次保存使用独立文件，避免覆盖其他案例或随应用分发的模板。
    const QString relativePath = QStringLiteral("testcases/%1.xml").arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    const QString path = TestCaseService::resolveXmlPath(relativePath);
    QSaveFile file(path);
    const auto bytes = doc.toByteArray();
    if (!QDir().mkpath(QFileInfo(path).absolutePath()) || !file.open(QIODevice::WriteOnly)
        || file.write(bytes) != bytes.size() || !file.commit()) {
        showError(tr("无法保存案例 XML。"));
        return;
    }
    tc->setXmlPath(relativePath);
    if (clearXml)
        tc->setFileName(QString());
    else if (!pendingXml.isEmpty())
        tc->setFileName(editor->property("xmlName").toString());
    const bool ok = id < 0 ? m_svc->addTestCase(tc.get()) : m_svc->updateTestCase(tc.get());
    if (!ok) {
        QFile::remove(path);
        showError(tr("无法保存案例。"));
        return;
    }
    m_view->setProperty("selectedId", tc->id());
    m_view->setProperty("editing", false);
    feedback(tr("案例已保存。"));
}

void TestCaseView::deleteCase(int id)
{
    if (!m_svc || id < 0)
        return;
    const auto *window = m_view ? m_view->window() : nullptr;
    const auto *toolbar = window ? window->contentItem()->findChild<QQuickItem *>(
        QStringLiteral("workbenchToolbar")) : nullptr;
    if (toolbar && toolbar->property("batchCaseId").toInt() == id) {
        feedback(tr("该案例仍有工位在使用，请先调整工位配置。"));
        return;
    }
    feedback(m_svc->deleteTestCase(id) ? tr("案例已删除。") : tr("无法删除该案例。"));
}

void TestCaseView::exportXml(int id, const QUrl &url)
{
    if (!m_svc || !url.isLocalFile())
        return;
    QString error;
    QString xml;
    if (id < 0) {
        xml = TestCaseXmlCodec::loadEmptyTemplate();
    } else {
        std::unique_ptr<TestCase> tc(m_svc->getTestCase(id, nullptr));
        xml = m_svc->loadCaseXml(id, &error);
        if (xml.isEmpty() && tc)
            xml = TestCaseXmlCodec::renderFromTestCase(tc.get());
    }
    if (xml.isEmpty()) {
        feedback(error.isEmpty() ? tr("无法读取 XML 内容。") : error);
        return;
    }
    QSaveFile file(url.toLocalFile());
    const auto data = xml.toUtf8();
    const bool ok = file.open(QIODevice::WriteOnly | QIODevice::Text)
        && file.write(data) == data.size() && file.commit();
    feedback(ok ? tr("XML 已保存。") : tr("无法写入所选文件。"));
}

void TestCaseView::importXml(int id, const QUrl &url)
{
    auto *editor = m_view ? m_view->findChild<QQuickItem *>(QStringLiteral("inlineCaseEditor")) : nullptr;
    if (!editor || !url.isLocalFile() || !m_view->property("editing").toBool()
        || m_view->property("selectedId").toInt() != id)
        return;

    constexpr int maxSize = 1024 * 1024;
    QFile file(url.toLocalFile());
    if (!file.open(QIODevice::ReadOnly) || file.size() > maxSize) {
        editor->setProperty("errorText", tr("请选择可读取且不超过 1 MB 的 XML 文件。"));
        return;
    }
    const auto content = file.read(maxSize + 1);
    QDomDocument doc;
    if (content.size() > maxSize || content.toUpper().contains("<!DOCTYPE") || !doc.setContent(content)
        || !doc.doctype().name().isEmpty() || doc.documentElement().tagName() != QStringLiteral("TCGL")) {
        editor->setProperty("errorText", tr("XML 格式错误，请选择不含 DOCTYPE 的 TCGL 文件。"));
        return;
    }
    QString error;
    const QString xml = doc.toString();
    auto header = doc.documentElement().firstChildElement(QStringLiteral("Header"));
    if (!header.isNull() && header.attribute(QStringLiteral("scope")).trimmed().isEmpty())
        header.setAttribute(QStringLiteral("scope"), QStringLiteral("draft"));
    RelayCaseRule rule;
    RelayWorkflow workflow;
    TestCase imported;
    QString scope;
    if (!RelayTestProfileService::parseCaseDefinition(doc.toString(), &scope, &rule, &workflow, &error)
        || !TestCaseXmlCodec::parse(content, &imported, &error)) {
        editor->setProperty("errorText", error);
        return;
    }

    const QVariant value = editor->property("executionDraft");
    QVariantMap draft = value.metaType() == QMetaType::fromType<QJSValue>()
        ? value.value<QJSValue>().toVariant().toMap() : value.toMap();
    const auto importedDraft = executionDraft(doc);
    for (auto it = importedDraft.cbegin(); it != importedDraft.cend(); ++it)
        draft.insert(it.key(), it.value());

    editor->setProperty("caseName", imported.name());
    editor->setProperty("version", imported.version());
    editor->setProperty("description", imported.description());
    editor->setProperty("scope", imported.scope());
    editor->setProperty("enabledCase", true);
    editor->setProperty("executionDraft", draft);
    editor->setProperty("xmlName", QFileInfo(file).fileName());
    editor->setProperty("errorText", QString());
    m_view->setProperty("pendingXml", xml);
    m_view->setProperty("clearXml", false);
    feedback(tr("XML 已读入，确认后保存案例。"));
}
