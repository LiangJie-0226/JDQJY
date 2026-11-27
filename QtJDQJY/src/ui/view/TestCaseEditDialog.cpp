/** @file TestCaseEditDialog.cpp @brief QML 案例表单与 XML 导入服务。 */
#include "TestCaseEditDialog.h"
#include "model/TestCase.h"
#include "service/TestCaseService.h"
#include "ui/DisplayMode.h"

#include <QDomDocument>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QQuickItem>
#include <QScreen>

TestCaseEditDialog::TestCaseEditDialog(const TestCase *tc, QWindow *parent)
    : m_xmlPath(tc ? tc->xmlPath() : QString()),
      m_fileName(tc ? tc->fileName() : QString())
{
    setTitle(tc ? tr("编辑案例") : tr("新增案例"));
    setFlags(Qt::Dialog | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
    setTransientParent(parent);
    setModality(Qt::WindowModal);
    setResizeMode(QQuickView::SizeRootObjectToView);
    setInitialProperties({
        {"touchMode", DisplayMode::touchEnabled()}, {"heading", title()},
        {"caseName", tc ? tc->name() : QString()},
        {"version", tc ? tc->version() : QStringLiteral("1.0")},
        {"description", tc ? tc->description() : QString()},
        {"scope", tc ? tc->scope() : QString()},
        {"enabledCase", !tc || tc->status() == 1}, {"xmlName", m_fileName}
    });
    setSource(QUrl(QStringLiteral("qrc:/qml/TestCaseEditor.qml")));
    if (auto *page = rootObject()) {
        connect(page, SIGNAL(xmlSelected(QUrl)), this, SLOT(chooseXml(QUrl)));
        connect(page, SIGNAL(clearRequested()), this, SLOT(clearXml()));
        connect(page, SIGNAL(saveRequested()), this, SLOT(save()));
        connect(page, SIGNAL(cancelRequested()), this, SLOT(close()));
    }
    const auto *targetScreen = parent ? parent->screen() : screen();
    const QRect available = targetScreen ? targetScreen->availableGeometry() : QRect(0, 0, 800, 600);
    resize(qMin(660, qMax(1, available.width() - 32)),
           qMin(630, qMax(1, available.height() - 64)));
    setPosition(available.center() - QPoint(width() / 2, height() / 2));
}

bool TestCaseEditDialog::exec()
{
    if (!rootObject())
        return false;
    m_saved = false;
    QEventLoop loop;
    connect(this, &QWindow::visibleChanged, &loop, [this, &loop] {
        if (!isVisible())
            loop.quit();
    });
    show();
    if (isVisible())
        loop.exec(QEventLoop::DialogExec);
    return m_saved;
}

void TestCaseEditDialog::chooseXml(const QUrl &url)
{
    auto *page = rootObject();
    if (!page || !url.isLocalFile())
        return;
    const QString path = url.toLocalFile();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        page->setProperty("errorText", tr("无法读取 XML 文件。"));
        return;
    }
    QDomDocument doc;
    const auto parsed = doc.setContent(file.readAll());
    file.close();
    if (!parsed) {
        page->setProperty("errorText", tr("XML 解析错误（第 %1 行 %2 列）：%3")
            .arg(parsed.errorLine).arg(parsed.errorColumn).arg(parsed.errorMessage));
        return;
    }
    const auto header = doc.documentElement().firstChildElement(QStringLiteral("Header"));
    if (header.isNull()) {
        page->setProperty("errorText", tr("未找到 <Header> 元素。"));
        return;
    }
    QString error;
    const QString imported = TestCaseService::importXmlFile(path, &error);
    if (imported.isEmpty()) {
        page->setProperty("errorText", error);
        return;
    }
    m_xmlPath = imported;
    m_fileName = QFileInfo(path).fileName();
    page->setProperty("scope", header.attribute(QStringLiteral("scope")).trimmed());
    page->setProperty("xmlName", m_fileName);
    page->setProperty("errorText", QString());
}

void TestCaseEditDialog::clearXml()
{
    m_xmlPath.clear();
    m_fileName.clear();
    if (auto *page = rootObject()) {
        page->setProperty("xmlName", QString());
        page->setProperty("errorText", QString());
    }
}

void TestCaseEditDialog::save()
{
    auto *page = rootObject();
    if (!page || page->property("caseName").toString().trimmed().isEmpty())
        return;
    m_saved = true;
    hide();
}

void TestCaseEditDialog::fillTo(TestCase *tc) const
{
    auto *page = rootObject();
    if (!tc || !page)
        return;
    tc->setName(page->property("caseName").toString().trimmed());
    tc->setVersion(page->property("version").toString().trimmed());
    tc->setDescription(page->property("description").toString().trimmed());
    tc->setScope(page->property("scope").toString().trimmed());
    tc->setStatus(page->property("enabledCase").toBool() ? 1 : 0);
    tc->setXmlPath(m_xmlPath);
    tc->setFileName(m_fileName);
}
