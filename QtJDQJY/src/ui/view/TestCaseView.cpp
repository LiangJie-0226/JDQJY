/** @file TestCaseView.cpp @brief 案例列表、查询及 XML 文件操作。 */
#include "TestCaseView.h"
#include "model/TestCase.h"
#include "service/RelayTestProfileService.h"
#include "service/TestCaseService.h"
#include "service/TestCaseXmlCodec.h"

#include <QDir>
#include <QDomDocument>
#include <QFile>
#include <QFileInfo>
#include <QQuickItem>
#include <QStandardPaths>
#include <QSaveFile>
#include <memory>

TestCaseView::TestCaseView(TestCaseService *svc, QQuickItem *page, QObject *parent)
    : QObject(parent), m_svc(svc)
{
    m_view = page;
    if (page)
        page->setProperty("downloadFolder", QUrl::fromLocalFile(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)));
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
    constexpr int pageSize = 10;
    const QString keyword = page->property("keyword").toString().trimmed();
    const int status = page->property("statusFilter").toInt();
    const int count = m_svc->totalCountFiltered(keyword, status);
    const int pages = qMax(1, (count + pageSize - 1) / pageSize);
    m_page = qBound(1, m_page, pages);
    const auto cases = m_svc->pageFiltered(keyword, status, m_page, pageSize, this);
    const QDir documents(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
    QVariantList rows;
    for (const auto *tc : cases) {
        RelayCaseRule rule;
        RelayWorkflow workflow;
        QString scope;
        const QString xml = TestCaseService::loadXmlFile(tc->xmlPath());
        const bool hasRule = !xml.isEmpty()
            && RelayTestProfileService::parseCaseDefinition(xml, &scope, &rule, &workflow, nullptr);
        QString mode;
        QString voltage;
        if (hasRule) {
            switch (rule.mode) {
            case RelayCaseRule::Mode::Rated:
                mode = tr("额定电压综合测试");
                break;
            case RelayCaseRule::Mode::Aging:
                mode = tr("老化测试");
                break;
            case RelayCaseRule::Mode::StepUp:
                mode = tr("步进升压测试");
                break;
            }
            voltage = rule.mode == RelayCaseRule::Mode::StepUp
                ? tr("%1 ～ %2").arg(rule.startVoltageMv).arg(rule.maxVoltageMv)
                : QString::number(rule.ratedVoltageMv);
        }
        rows.append(QVariantMap{
            {"caseId", tc->id()}, {"name", tc->name()}, {"version", tc->version()},
            {"description", tc->description()}, {"scope", tc->scope()},
            {"linked", m_svc->linkedTemplateCodes(tc->id()).join(QStringLiteral("、"))},
            {"created", tc->createdAt().toString(QStringLiteral("yyyy-MM-dd HH:mm"))},
            {"enabledCase", tc->status() == 1}, {"fileName", tc->fileName()},
            {"executionMode", mode}, {"executionVoltage", voltage},
            {"stepUp", hasRule && rule.mode == RelayCaseRule::Mode::StepUp},
            {"suggestedFile", QUrl::fromLocalFile(documents.filePath(QFileInfo(tc->fileName()).fileName()))}
        });
    }
    qDeleteAll(cases);
    page->setProperty("cases", rows);
    page->setProperty("currentPage", m_page);
    page->setProperty("pageCount", pages);
    page->setProperty("totalCount", count);
}

void TestCaseView::feedback(const QString &message)
{
    if (auto *page = m_view)
        page->setProperty("feedback", message);
}

void TestCaseView::search()
{
    feedback(QString());
    changePage(1);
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
    const QUrl pendingXml = m_view->property("pendingXml").toUrl();
    if (pendingXml.isLocalFile()) {
        QFile file(pendingXml.toLocalFile());
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            showError(tr("无法读取 XML 文件。"));
            return;
        }
        QDomDocument doc;
        const auto parsed = doc.setContent(file.readAll());
        file.close();
        if (!parsed) {
            showError(tr("XML 解析错误（第 %1 行 %2 列）：%3")
                      .arg(parsed.errorLine).arg(parsed.errorColumn).arg(parsed.errorMessage));
            return;
        }
        const auto header = doc.documentElement().firstChildElement(QStringLiteral("Header"));
        if (header.isNull()) {
            showError(tr("未找到 <Header> 元素。"));
            return;
        }
        QString error;
        const QString imported = TestCaseService::importXmlFile(pendingXml.toLocalFile(), &error);
        if (imported.isEmpty()) {
            showError(error);
            return;
        }
        tc->setXmlPath(imported);
        tc->setFileName(QFileInfo(file).fileName());
        tc->setScope(header.attribute(QStringLiteral("scope")).trimmed());
    } else if (m_view->property("clearXml").toBool()) {
        tc->setXmlPath(QString());
        tc->setFileName(QString());
    }
    const bool ok = id < 0 ? m_svc->addTestCase(tc.get()) : m_svc->updateTestCase(tc.get());
    if (!ok) {
        showError(tr("无法保存案例。"));
        return;
    }
    m_view->setProperty("selectedId", tc->id());
    m_view->setProperty("editing", false);
    feedback(tr("案例已保存。"));
}

void TestCaseView::deleteCase(int id)
{
    if (m_svc && id >= 0)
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
    if (!m_svc || !url.isLocalFile())
        return;
    const QString path = url.toLocalFile();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        feedback(tr("无法读取 XML 文件。"));
        return;
    }
    const auto content = file.readAll();
    file.close();
    std::unique_ptr<TestCase> tc(id < 0 ? new TestCase : m_svc->getTestCase(id, nullptr));
    QString error;
    if (!tc || !TestCaseXmlCodec::parse(content, tc.get(), &error)) {
        feedback(error.isEmpty() ? tr("无法加载案例。") : error);
        return;
    }
    const auto imported = TestCaseService::importXmlFile(path, &error);
    if (imported.isEmpty()) {
        feedback(error);
        return;
    }
    tc->setXmlPath(imported);
    if (id < 0)
        tc->setStatus(1);
    tc->setFileName(QFileInfo(path).fileName());
    const bool ok = id < 0 ? m_svc->addTestCase(tc.get()) : m_svc->updateTestCase(tc.get());
    feedback(ok ? tr("案例已导入。") : tr("无法保存导入的案例。"));
}
