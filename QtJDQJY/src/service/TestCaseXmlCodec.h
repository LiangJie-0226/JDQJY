/**
 * @file TestCaseXmlCodec.h
 * @brief 测试案例 XML 编解码器（运行时模板 + 宽松解析）。
 *
 * 作者：LiangJie
 * 创建时间：2026-04-29
 * 修改时间：2026-04-29
 *
 * 设计要点：
 *   - 模板文件位于 <Settings::testcaseTemplateDir>/testcase.xml，运维可直接编辑
 *   - 模板缺失时使用内置兜底模板，保证首次运行可用
 *   - 占位符 {NAME}/{VERSION}/{DESC}/{SCOPE}/{DATE} 仅做字面替换
 *   - 解析策略：宽松。仅校验 XML 语法，不强制节点结构（决策 6）
 */
#ifndef TESTCASEXMLCODEC_H
#define TESTCASEXMLCODEC_H

#include <QString>
#include <QByteArray>

class TestCase;

class TestCaseXmlCodec
{
public:
    /**
     * @brief 读取空白模板（占位符保留字面），用于"下载模板"按钮。
     * @return 模板 XML 字符串。
     */
    static QString loadEmptyTemplate();

    /**
     * @brief 用 TestCase 字段渲染模板，得到完整 XML。
     * @param tc 预填充的 TestCase 对象。
     * @return 渲染后的完整 XML 字符串。
     */
    static QString renderFromTestCase(const TestCase *tc);

    /**
     * @brief 宽松解析：仅校验 XML 语法 + 提取 Header 元数据。
     * @param data    XML 原始字节
     * @param out     [out] 写入 name/version/description/scope/xmlContent
     * @param errMsg  [out] 语法错误时填写错误信息
     * @return 语法合法返回 true；out 字段尽力填充，缺失节点不视为失败
     */
    static bool parse(const QByteArray &data, TestCase *out, QString *errMsg);

private:
    /**
     * @brief 解析当前模板目录，确保返回的目录存在（不存在则创建）。
     * @return 模板文件所在目录路径。
     */
    static QString resolveTemplateDir();

    /**
     * @brief 内置兜底模板内容（外部模板文件缺失时使用）。
     * @return 默认模板 XML 字符串。
     */
    static QString builtinFallbackTemplate();
};

#endif // TESTCASEXMLCODEC_H
