/** @file TemplateView.cpp @brief 型号列表的 QML 界面与型号服务连接。 */
#include "TemplateView.h"
#include "TemplateEditDialog.h"
#include "model/RelayTemplate.h"
#include "service/TemplateService.h"

#include <QQuickItem>
#include <memory>

TemplateView::TemplateView(TemplateService *svc, QQuickItem *page, QObject *parent)
    : QObject(parent), m_svc(svc)
{
    m_view = page;
    if (auto *page = m_view) {
        connect(page, SIGNAL(searchRequested()), this, SLOT(onSearchEdited()));
        connect(page, SIGNAL(pageRequested(int)), this, SLOT(onPageChanged(int)));
        connect(page, SIGNAL(addRequested()), this, SLOT(onAddClicked()));
        connect(page, SIGNAL(editRequested(int)), this, SLOT(onEditClicked(int)));
        connect(page, SIGNAL(previewRequested(int)), this, SLOT(onEditClicked(int)));
        connect(page, SIGNAL(deleteConfirmed(int)), this, SLOT(onDeleteClicked(int)));
    }
    if (m_svc)
        connect(m_svc, &TemplateService::templatesChanged, this, &TemplateView::reload);
    reload();
}

void TemplateView::reload()
{
    auto *page = m_view;
    if (!page || !m_svc)
        return;
    constexpr int pageSize = 15;
    const QString keyword = page->property("keyword").toString().trimmed();
    const QString voltage = page->property("voltageFilter").toString();
    const int contacts = page->property("contactFilter").toInt();
    const int count = m_svc->totalCountFiltered(keyword, voltage, contacts);
    const int pages = qMax(1, (count + pageSize - 1) / pageSize);
    m_page = qBound(1, m_page, pages);
    QVariantList models;
    const auto records = m_svc->pageFiltered(keyword, voltage, contacts, m_page, pageSize, this);
    const QStringList metricNames{tr("功率"), tr("阻抗"), tr("吸合电压"), tr("保持电压"),
        tr("释放电压"), tr("接触电阻"), tr("吸合时间"), tr("释放时间"), tr("吸合回跳"),
        tr("吸合断开"), tr("释放断开"), tr("释放回跳")};
    for (const auto *record : records) {
        QStringList metrics;
        for (int i = 0; i < metricNames.size(); ++i) {
            if (record->enabledItems() & (1 << i))
                metrics.append(metricNames.at(i) + ((record->requiredItems() & (1 << i)) ? tr("（必测）") : QString()));
        }
        models.append(QVariantMap{
            {"modelId", record->id()}, {"code", record->code()}, {"name", record->modelName()},
            {"voltage", record->voltageType()}, {"contacts", record->contactGroups()},
            {"manufacturer", record->manufacturer()}, {"metrics", metrics.join(QStringLiteral("、"))},
            {"active", record->recordStatus() == RecordStatus::Active},
            {"coil", tr("≤ %1 W · %2～%3 Ω").arg(record->powerMax(), 0, 'f', 3)
                .arg(record->coilRMin(), 0, 'f', 1).arg(record->coilRMax(), 0, 'f', 1)}
        });
    }
    qDeleteAll(records);
    page->setProperty("models", models);
    page->setProperty("currentPage", m_page);
    page->setProperty("pageCount", pages);
    page->setProperty("totalCount", count);
}

void TemplateView::onAddClicked()
{
    openEditor(-1);
}

void TemplateView::onEditClicked(int templateId)
{
    if (templateId < 0 || !m_view || !m_svc)
        return;
    if (senderSignalIndex() == m_view->metaObject()->indexOfSignal("previewRequested(int)")) {
        auto *form = qobject_cast<QQuickItem *>(m_view->property("previewItem").value<QObject *>());
        std::unique_ptr<RelayTemplate> model(m_svc->getTemplate(templateId, nullptr));
        if (form && model) {
            // 预览控制器跟随表单生命周期，切换型号时断开旧案例的信号。
            const QString name = QStringLiteral("modelPreviewController");
            delete form->findChild<TemplateEditDialog *>(name, Qt::FindDirectChildrenOnly);
            auto *preview = new TemplateEditDialog(model.get(), m_svc, form, form);
            preview->setObjectName(name);
        }
        return;
    }
    openEditor(templateId);
}

void TemplateView::openEditor(int templateId)
{
    if (!m_svc || !m_view || m_view->property("editorOpen").toBool())
        return;

    std::unique_ptr<RelayTemplate> model(templateId < 0
        ? new RelayTemplate : m_svc->getTemplate(templateId, nullptr));
    if (!model) {
        m_view->setProperty("feedback", tr("无法读取该型号。"));
        return;
    }
    m_view->setProperty("feedback", QString());
    if (templateId < 0)
        m_view->setProperty("currentSection", 0);
    m_view->setProperty("editorTitle", templateId < 0
        ? tr("新增型号") : tr("编辑型号 · %1").arg(model->code()));
    m_view->setProperty("editorOpen", true);
    auto *form = qobject_cast<QQuickItem *>(m_view->property("editorItem").value<QObject *>());
    auto *editor = new TemplateEditDialog(templateId < 0 ? nullptr : model.get(), m_svc, form, this);
    if (!editor->isReady()) {
        editor->deleteLater();
        m_view->setProperty("editorOpen", false);
        m_view->setProperty("feedback", tr("无法加载型号编辑界面。"));
        return;
    }
    auto *record = model.release();
    record->setParent(editor);
    const auto closeEditor = [this, editor, form] {
        // 页内 Loader 销毁是延迟的，关闭时立即断开旧表单的编辑信号。
        disconnect(form, nullptr, editor, nullptr);
        m_view->setProperty("editorOpen", false);
        editor->deleteLater();
    };
    connect(editor, &TemplateEditDialog::cancelled, this, closeEditor);
    connect(editor, &TemplateEditDialog::saved, this, [this, editor, record, form, templateId, closeEditor] {
        editor->fillTo(record);
        QString error;
        if (!editor->saveConfiguration(m_svc, record, templateId < 0, &error)) {
            const QString message = error.isEmpty() ? tr("无法保存型号，请检查日志。") : error;
            form->setProperty("feedback", message);
            m_view->setProperty("feedback", message);
            return;
        }
        m_view->setProperty("selectedModelId", record->id());
        closeEditor();
        m_view->setProperty("feedback", tr("型号配置已保存。"));
    });
}

void TemplateView::onDeleteClicked(int templateId)
{
    if (!m_svc || templateId < 0)
        return;
    QString error;
    const bool ok = m_svc->deleteTemplate(templateId, &error);
    if (auto *page = m_view)
        page->setProperty("feedback", ok ? tr("型号已删除。")
                                       : error.isEmpty() ? tr("删除失败。") : error);
}

void TemplateView::onSearchEdited()
{
    onPageChanged(1);
}

void TemplateView::onPageChanged(int page)
{
    m_page = page;
    reload();
}
