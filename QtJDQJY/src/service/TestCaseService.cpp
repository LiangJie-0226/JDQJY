/**
 * @file TestCaseService.cpp
 * @brief TestCaseService 实现：薄包装 TestCaseRepo + XML文件加载 + 变更通知。
 */
#include "TestCaseService.h"
#include "persist/Repository/TestCaseRepo.h"
#include "persist/Repository/TemplateCaseLinkRepo.h"
#include "model/TestCase.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>

TestCaseService::TestCaseService(QObject *parent)
    : QObject(parent) {}

/**
 * @brief 新增测试案例，成功后 emit testCasesChanged()。
 * @param tc TestCase 对象指针。
 * @return 插入成功返回 true。
 */
bool TestCaseService::addTestCase(TestCase *tc)
{
    bool ok = TestCaseRepo::insert(tc);
    if (ok) emit testCasesChanged();
    return ok;
}

/**
 * @brief 更新已有案例，成功后 emit testCasesChanged()。
 * @param tc TestCase 对象指针。
 * @return 更新成功返回 true。
 */
bool TestCaseService::updateTestCase(TestCase *tc)
{
    bool ok = TestCaseRepo::update(tc);
    if (ok) emit testCasesChanged();
    return ok;
}

/**
 * @brief 按主键删除案例，成功后 emit testCasesChanged()。
 * @param id test_case_id。
 * @return 删除成功返回 true。
 */
bool TestCaseService::deleteTestCase(int id)
{
    bool ok = TestCaseRepo::remove(id);
    if (ok) emit testCasesChanged();
    return ok;
}

/**
 * @brief 按主键查询单条测试案例。
 * @param id     test_case_id。
 * @param parent QObject 父对象。
 * @return 查到时返回 TestCase；未查到返回 nullptr。
 */
TestCase *TestCaseService::getTestCase(int id, QObject *parent)
{
    return TestCaseRepo::findById(id, parent);
}

QString TestCaseService::loadCaseXml(int id, QString *err)
{
    TestCase *tc = TestCaseRepo::findById(id);
    if (!tc) {
        if (err)
            *err = QStringLiteral("测试案例不存在（id=%1）").arg(id);
        return QString();
    }
    const QString rel = tc->xmlPath();
    delete tc;
    return loadXmlFile(rel, err);
}

QString TestCaseService::dataDir()
{
    return QCoreApplication::applicationDirPath() + QStringLiteral("/data");
}

QString TestCaseService::resolveXmlPath(const QString &rel)
{
    if (rel.trimmed().isEmpty())
        return QString();
    return QDir(dataDir()).filePath(rel);
}

QString TestCaseService::loadXmlFile(const QString &rel, QString *err)
{
    if (rel.trimmed().isEmpty()) {
        if (err)
            *err = QStringLiteral("测试案例未配置XML文件路径");
        return QString();
    }
    const QString abs = resolveXmlPath(rel);
    QFile file(abs);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (err)
            *err = QStringLiteral("测试案例XML文件无法打开：%1（相对路径：%2）").arg(abs, rel);
        return QString();
    }
    const QString xml = QString::fromUtf8(file.readAll());
    file.close();
    if (xml.trimmed().isEmpty() && err)
        *err = QStringLiteral("测试案例XML文件为空：%1").arg(abs);
    return xml;
}

QString TestCaseService::importXmlFile(const QString &sourceAbs, QString *err)
{
    const QFileInfo info(sourceAbs);
    if (!info.isFile()) {
        if (err)
            *err = QStringLiteral("源XML文件不存在：%1").arg(sourceAbs);
        return QString();
    }
    const QDir targetDir = QDir(dataDir());
    if (!targetDir.mkpath(QStringLiteral("testcases"))) {
        if (err)
            *err = QStringLiteral("无法创建案例目录：%1").arg(targetDir.filePath(QStringLiteral("testcases")));
        return QString();
    }
    const QString rel = QStringLiteral("testcases/%1").arg(info.fileName());
    const QString dest = resolveXmlPath(rel);
    if (QFile::exists(dest) && !QFile::remove(dest)) {
        if (err)
            *err = QStringLiteral("无法覆盖既有案例文件：%1").arg(dest);
        return QString();
    }
    if (!QFile::copy(sourceAbs, dest)) {
        if (err)
            *err = QStringLiteral("复制案例文件失败：%1 → %2").arg(sourceAbs, dest);
        return QString();
    }
    return rel;
}

QStringList TestCaseService::linkedTemplateCodes(int id) const
{
    return TemplateCaseLinkRepo::findTemplateCodesForCase(id);
}

/**
 * @brief 多条件过滤 + 分页查询案例列表（含 xml_path，无大字段IO）。
 * @param keyword      关键词模糊匹配。
 * @param statusFilter 状态过滤（0=禁用,1=启用,-1=全部）。
 * @param page         页码（1基）。
 * @param pageSize     每页记录数。
 * @param parent       QObject 父对象。
 * @return TestCase 列表。
 */
QList<TestCase *> TestCaseService::pageFiltered(
    const QString &keyword, int statusFilter,
    int page, int pageSize, QObject *parent)
{
    if (page < 1) page = 1;
    int offset = (page - 1) * pageSize;
    return TestCaseRepo::findPageFiltered(
        keyword, statusFilter, offset, pageSize, parent);
}

/**
 * @brief 统计多条件过滤下的案例总数。
 * @param keyword      关键词过滤。
 * @param statusFilter 状态过滤。
 * @return 匹配的记录总数。
 */
int TestCaseService::totalCountFiltered(const QString &keyword, int statusFilter)
{
    return TestCaseRepo::countFiltered(keyword, statusFilter);
}
