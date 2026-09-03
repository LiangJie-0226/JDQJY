/**
 * @file TestCaseEditDialog.cpp
 * @brief 测试案例新增/编辑对话框实现。
 */
#include "TestCaseEditDialog.h"
#include "service/TestCaseService.h"
#include "model/TestCase.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QTextEdit>
#include <QCheckBox>
#include <QPushButton>
#include <QDialogButtonBox>
#include <QMessageBox>
#include <QFileDialog>
#include <QFile>
#include <QFileInfo>
#include <QDomDocument>

TestCaseEditDialog::TestCaseEditDialog(TestCase *tc, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tc ? QStringLiteral("编辑案例") : QStringLiteral("新增案例"));
    setMinimumSize(520, 420);
    buildUi();

    if (tc) {
        m_editName->setText(tc->name());
        m_editVersion->setText(tc->version());
        m_editDesc->setPlainText(tc->description());
        m_editScope->setText(tc->scope());
        m_chkActive->setChecked(tc->status() == 1);
        m_xmlPath   = tc->xmlPath();
        m_fileName   = tc->fileName();
        m_lblXmlFile->setText(m_fileName.isEmpty() ? QStringLiteral("无") : m_fileName);
    }
}

void TestCaseEditDialog::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(20, 16, 20, 16);
    root->setSpacing(14);

    auto *form = new QGridLayout();
    form->setColumnStretch(1, 1);
    form->setHorizontalSpacing(10);
    form->setVerticalSpacing(8);

    auto makeLabel = [this](const QString &text) {
        auto *l = new QLabel(text, this);
        l->setStyleSheet("color:#8ea6c7; font-size:12px;");
        return l;
    };

    // 案例名称
    form->addWidget(makeLabel(QStringLiteral("案例名称 *")), 0, 0);
    m_editName = new QLineEdit(this);
    m_editName->setPlaceholderText(QStringLiteral("请输入案例名称"));
    form->addWidget(m_editName, 0, 1);

    // 版本
    form->addWidget(makeLabel(QStringLiteral("版本")), 1, 0);
    m_editVersion = new QLineEdit(this);
    m_editVersion->setText(QStringLiteral("1.0"));
    m_editVersion->setPlaceholderText(QStringLiteral("如：1.0"));
    form->addWidget(m_editVersion, 1, 1);

    // 描述
    form->addWidget(makeLabel(QStringLiteral("描述")), 2, 0, Qt::AlignTop);
    m_editDesc = new QTextEdit(this);
    m_editDesc->setPlaceholderText(QStringLiteral("请输入案例描述"));
    m_editDesc->setMaximumHeight(60);
    m_editDesc->setStyleSheet(
        "QTextEdit {"
        "  background-color: rgba(8,17,31,160);"
        "  color: #ebf3ff;"
        "  border: 1px solid rgba(84,143,255,46);"
        "  border-radius: 10px;"
        "  padding: 6px 10px;"
        "  selection-background-color: rgba(85,216,255,80);"
        "  font-family: \"JetBrains Mono\", \"Cascadia Mono\", \"Consolas\", monospace;"
        "}"
        "QTextEdit:focus {"
        "  border-color: rgba(85,216,255,140);"
        "}");
    form->addWidget(m_editDesc, 2, 1);

    // XML说明范围；实际型号适用性由型号-案例关联表维护
    form->addWidget(makeLabel(QStringLiteral("XML范围说明")), 3, 0);
    m_editScope = new QLineEdit(this);
    m_editScope->setPlaceholderText(QStringLiteral("从XML Header.scope读取，仅用于说明"));
    m_editScope->setToolTip(QStringLiteral("型号适用范围以型号管理中的案例关联为准"));
    form->addWidget(m_editScope, 3, 1);

    // 状态
    form->addWidget(makeLabel(QStringLiteral("是否启用")), 4, 0);
    m_chkActive = new QCheckBox(QStringLiteral("启用"), this);
    m_chkActive->setChecked(true);
    m_chkActive->setStyleSheet("color:#c8d6e5; font-size:12px;");
    form->addWidget(m_chkActive, 4, 1);

    // XML 文件
    form->addWidget(makeLabel(QStringLiteral("XML 文件")), 5, 0);
    auto *xmlRow = new QHBoxLayout();
    xmlRow->setSpacing(8);

    m_lblXmlFile = new QLabel(QStringLiteral("无"), this);
    m_lblXmlFile->setStyleSheet("color:#c8d6e5; font-size:12px;");
    m_lblXmlFile->setWordWrap(true);
    xmlRow->addWidget(m_lblXmlFile, 1);

    auto *btnUpload = new QPushButton(QStringLiteral("上传"), this);
    btnUpload->setObjectName(QStringLiteral("GhostBtn"));
    btnUpload->setFixedSize(72, 26);
    connect(btnUpload, &QPushButton::clicked, this, [this]() {
        QString filePath = QFileDialog::getOpenFileName(this,
            QStringLiteral("选择 XML 文件"), QString(),
            QStringLiteral("XML 文件 (*.xml)"));
        if (filePath.isEmpty()) return;
        QFile f(filePath);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return;
        QByteArray data = f.readAll();
        f.close();
        QDomDocument doc;
        const QDomDocument::ParseResult parseResult = doc.setContent(data);
        if (!parseResult) {
            QMessageBox::warning(this, QStringLiteral("解析失败"),
                QStringLiteral("XML 解析错误（第 %1 行 %2 列）：%3")
                    .arg(parseResult.errorLine)
                    .arg(parseResult.errorColumn)
                    .arg(parseResult.errorMessage));
            return;
        }
        const QDomElement header = doc.documentElement().firstChildElement(QStringLiteral("Header"));
        if (header.isNull()) {
            QMessageBox::warning(this, QStringLiteral("格式错误"), QStringLiteral("未找到 <Header> 元素。"));
            return;
        }
        /* 解析通过即导入数据目录并记录相对路径；数据库不保存XML内容。 */
        QString err;
        const QString rel = TestCaseService::importXmlFile(filePath, &err);
        if (rel.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("导入失败"), err);
            return;
        }
        m_editScope->setText(header.attribute(QStringLiteral("scope")).trimmed());
        m_xmlPath = rel;
        m_fileName = QFileInfo(filePath).fileName();
        m_lblXmlFile->setText(m_fileName);
    });

    auto *btnClear = new QPushButton(QStringLiteral("清除"), this);
    btnClear->setObjectName(QStringLiteral("DangerBtn"));
    btnClear->setFixedSize(72, 26);
    connect(btnClear, &QPushButton::clicked, this, [this]() {
        /* 仅解除关联；数据目录中的文件保留，供其他案例或人工复用。 */
        m_xmlPath.clear();
        m_fileName.clear();
        m_lblXmlFile->setText(QStringLiteral("无"));
    });

    xmlRow->addWidget(btnUpload);
    xmlRow->addWidget(btnClear);
    form->addLayout(xmlRow, 5, 1);

    root->addLayout(form);
    root->addStretch(1);

    auto *btns = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    btns->button(QDialogButtonBox::Save)->setText(QStringLiteral("保存"));
    btns->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    connect(btns, &QDialogButtonBox::accepted, this, [this]() {
        if (m_editName->text().trimmed().isEmpty()) {
            m_editName->setFocus();
            return;
        }
        accept();
    });
    connect(btns, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(btns);
}

void TestCaseEditDialog::fillTo(TestCase *tc) const
{
    if (!tc) return;
    tc->setName(m_editName->text().trimmed());
    tc->setVersion(m_editVersion->text().trimmed());
    tc->setDescription(m_editDesc->toPlainText().trimmed());
    tc->setScope(m_editScope->text().trimmed());
    tc->setStatus(m_chkActive->isChecked() ? 1 : 0);
    tc->setXmlPath(m_xmlPath);
    tc->setFileName(m_fileName);
}
