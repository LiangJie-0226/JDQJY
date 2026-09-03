/**
 * @file TestCaseXmlCodec.cpp
 * @brief 测试案例 XML 编解码器实现。
 *
 * 作者：LiangJie
 * 创建时间：2026-04-29
 * 修改时间：2026-04-29
 */
#include "TestCaseXmlCodec.h"
#include "model/TestCase.h"
#include "util/Settings.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDomDocument>
#include <QFile>
#include <QFileInfo>

namespace {
constexpr const char *kTemplateFileName = "testcase.xml";

/// 占位符替换：仅做字面替换，区分大小写
QString applyPlaceholders(QString tpl, const TestCase *tc)
{
    return tpl
        .replace(QStringLiteral("{NAME}"),    tc->name())
        .replace(QStringLiteral("{VERSION}"), tc->version())
        .replace(QStringLiteral("{DESC}"),    tc->description())
        .replace(QStringLiteral("{SCOPE}"),   tc->scope())
        .replace(QStringLiteral("{DATE}"),
                 QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd")));
}
} // namespace

/**
 * @brief 获取模板目录路径：优先使用用户配置，回退到 app/data/templates。
 * @return 模板目录绝对路径（自动创建）。
 */
QString TestCaseXmlCodec::resolveTemplateDir()
{
    const QString configured =
        Settings::instance()->value(
            QStringLiteral("system_config/testcase_template_dir"),
            QString()).toString().trimmed();

    QString dir = configured.isEmpty()
        ? QCoreApplication::applicationDirPath() + QStringLiteral("/data/templates")
        : configured;

    QDir().mkpath(dir);
    return dir;
}

/**
 * @brief 加载空白 XML 模板：若文件缺失则自动写入兜底模板。
 * @return 模板 XML 字符串。
 */
QString TestCaseXmlCodec::loadEmptyTemplate()
{
    const QString path = resolveTemplateDir() + QLatin1Char('/') + kTemplateFileName;
    QFile f(path);
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        const QByteArray data = f.readAll();
        if (!data.isEmpty())
            return QString::fromUtf8(data);
    }
    // 模板文件缺失或为空：写入兜底模板，保证下次运维可见到文件
    const QString fallback = builtinFallbackTemplate();
    if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        f.write(fallback.toUtf8());
        f.close();
    }
    return fallback;
}

/**
 * @brief 从 TestCase 对象渲染完整 XML：加载模板 → 替换占位符。
 * @param tc TestCase 对象（name/version/description/scope 用于占位符）。
 * @return 渲染后的完整 XML 字符串。
 */
QString TestCaseXmlCodec::renderFromTestCase(const TestCase *tc)
{
    if (!tc) return {};
    return applyPlaceholders(loadEmptyTemplate(), tc);
}

/**
 * @brief 解析 XML 数据，提取 Header 元数据写入 TestCase 对象。
 * @param data   原始 XML 字节。
 * @param out    输出 TestCase 对象。
 * @param errMsg 出错时写入错误信息（可为 nullptr）。
 * @return 解析成功返回 true；格式错误返回 false 并在 errMsg 写入详情。
 */
bool TestCaseXmlCodec::parse(const QByteArray &data, TestCase *out, QString *errMsg)
{
    if (!out) return false;

    QDomDocument doc;
    const QDomDocument::ParseResult parseResult = doc.setContent(data);
    if (!parseResult) {
        if (errMsg)
            *errMsg = QStringLiteral("XML 语法错误（第 %1 行 %2 列）：%3")
                          .arg(parseResult.errorLine)
                          .arg(parseResult.errorColumn)
                          .arg(parseResult.errorMessage);
        return false;
    }

    // 宽松策略（决策 6）：尽力提取 Header 元数据，缺失给空字符串
    const QDomElement root   = doc.documentElement();
    const QDomElement header = root.firstChildElement(QStringLiteral("Header"));

    out->setName(header.attribute(QStringLiteral("name"),      QStringLiteral("未命名")));
    out->setVersion(header.attribute(QStringLiteral("tcVersion"), QStringLiteral("1.0")));
    out->setDescription(header.attribute(QStringLiteral("desc")));
    out->setScope(header.attribute(QStringLiteral("scope")));
    /* XML内容不入库：调用方负责通过TestCaseService::importXmlFile落盘并回填xml_path。 */
    return true;
}

/**
 * @brief 返回内置兜底 XML 模板（与 data/templates/testcase.xml 保持同步）。
 * @return 硬编码的 TCGL 格式 XML 字符串。
 */
QString TestCaseXmlCodec::builtinFallbackTemplate()
{
    // 与 RelayTesterHost/data/templates/testcase.xml 保持同步
    return QStringLiteral(
R"(<?xml version="1.0" encoding="UTF-8"?>
<TCGL schemaVersion="1.0">
    <Header basic="继电器智能校验装置测试案例" cabinetNum="" desc="{DESC}" name="{NAME}" scope="{SCOPE}" slotNum="" startTime="" tcForm="0" tcType="2" tcVersion="{VERSION}" tool="测试测例">
        <History>
            <Hitem check="" revision="" version="{VERSION}" what="" when="{DATE}" who="SYSTEM" why="系统生成"/>
        </History>
    </Header>
    <Preparation>
        <step LAY_TABLE_INDEX="0" content="检查待测试设备型号" id="1" record="" state="0"/>
        <step LAY_TABLE_INDEX="1" content="检查设备外观" id="2" record="" state="0"/>
    </Preparation>
    <RelayTestRule mode="RATED" ratedVoltageMv="24000"/>
    <Workflow mode="RATED">
        <Step order="1" code="SAFE_CHECK" owner="MCU" action="检查安全状态和初始触点"/>
        <Step order="2" code="SET_POWER" owner="Qt" voltageSource="ratedVoltageMv" action="设置额定电压"/>
        <Step order="3" code="ARM_ACQUISITION" owner="MCU" action="启动采集和边沿捕获"/>
        <Step order="4" code="SET_K0" owner="MCU" state="1" action="闭合K0"/>
        <Step order="5" code="SET_NMOS" owner="MCU" state="1" timestamp="t0" action="线圈上电"/>
        <Step order="6" code="MEASURE_PICKUP" owner="MCU" action="计算吸合阶段指标"/>
        <Step order="7" code="SET_NMOS" owner="MCU" state="0" timestamp="t2" action="线圈断电"/>
        <Step order="8" code="MEASURE_RELEASE" owner="MCU" action="计算释放阶段指标"/>
        <Step order="9" code="SAFE_FINISH" owner="Qt+MCU" action="安全收尾并汇总结果"/>
    </Workflow>
    <SafetyFinalize order="NMOS_OFF,CONTACT_SOURCE_OFF,POWER_ZERO,K0_OFF"/>
    <TCG>
        <TcgSetting desc="">
            <Setting device="" group="" type="" name="" desc=""/>
        </TcgSetting>
        <STCG method="设备测试" name="{NAME}" standard="测试设备功能是否正常">
            <TC code="1" desc="" loopInterval="10000" loopSize="1" name="{NAME}测试">
                <Configure desc="" name="">
                    <CabinetConfigure desc="配置" name="配置">
                    </CabinetConfigure>
                </Configure>
            </TC>
        </STCG>
    </TCG>
    <DeviceDefine>
        <Console desc="前置机" ip="" port="" type="48"/>
        <CCMTS desc="采控装置" ip="" port="" type="16"/>
        <Onlly desc="继保测试仪" ip="" port="" type="32"/>
        <Ainuo desc="艾诺电源" ip="" port="" type="3"/>
    </DeviceDefine>
</TCGL>
)");
}
