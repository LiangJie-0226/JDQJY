/**
 * @file IndustrialFilePicker.h
 * @brief 为 QML 提供使用应用主题的文件和目录选择器。
 * @author Liangjie
 * @date 2026-11-26
 */
#pragma once

#include <QFileDialog>
#include <QQuickItem>
#include <QQuickWindow>
#include <QUrl>

/** @brief 只负责选择路径，打开、保存和导出由调用页面处理。 */
class IndustrialFilePicker : public QObject
{
    Q_OBJECT
public:
    enum Mode { OpenFile, SaveFile, Directory };
    Q_ENUM(Mode)

    /** @brief 弹出应用内选择器，取消时返回空 URL。 */
    Q_INVOKABLE QUrl choose(QQuickItem *owner, Mode mode, const QString &title,
                            const QUrl &initial, const QString &filter, const QString &suffix) const
    {
        if (!owner || !owner->window())
            return {};

        QFileDialog dialog;
        // 应用内窗口可继承工业主题，同时保留 Qt 的文件筛选与覆盖确认。
        dialog.setOption(QFileDialog::DontUseNativeDialog);
        dialog.setFileMode(mode == Directory ? QFileDialog::Directory
                                              : mode == SaveFile ? QFileDialog::AnyFile : QFileDialog::ExistingFile);
        dialog.setOption(QFileDialog::ShowDirsOnly, mode == Directory);
        dialog.setAcceptMode(mode == SaveFile ? QFileDialog::AcceptSave : QFileDialog::AcceptOpen);
        dialog.setWindowTitle(title);
        if (!filter.isEmpty())
            dialog.setNameFilter(filter);
        if (!suffix.isEmpty())
            dialog.setDefaultSuffix(suffix);
        if (initial.isLocalFile()) {
            if (mode == Directory)
                dialog.setDirectory(initial.toLocalFile());
            else
                dialog.selectFile(initial.toLocalFile());
        }
        dialog.winId();
        dialog.windowHandle()->setTransientParent(owner->window());
        dialog.setWindowModality(Qt::WindowModal);
        return dialog.exec() == QDialog::Accepted ? dialog.selectedUrls().value(0) : QUrl();
    }
};
