#ifndef SETTINGSVALIDATION_H
#define SETTINGSVALIDATION_H
#include "SettingMeta.h"
#include <QVariantMap>
#include <QDir>
#include <QFileInfo>
#include <QCoreApplication>
#include <cmath>
namespace SettingsValidation {
// 纯校验，不创建目录、不写INI或数据库；current用于校验只改一个字段的情况。
inline bool normalize(const QVariantMap &submitted, const QVariantMap &current,
                      QVariantMap *output, QString *error) {
    QVariantMap normalized, effective=current;
    const auto fail=[&](const QString &message){if(error)*error=message;return false;};
    for(auto it=submitted.cbegin();it!=submitted.cend();++it) {
        const SettingMeta *meta=nullptr;
        for(const auto &candidate:defaultSettingMetas()) if(candidate.key==it.key()){meta=&candidate;break;}
        if(!meta) return fail(QStringLiteral("未知设置项：%1").arg(it.key()));
        QVariant value=it.value();
        if(meta->type=="spin" || meta->type=="doublespin") {
            bool ok=false; const double number=value.toString().toDouble(&ok);
            if(!ok || !std::isfinite(number) || number<meta->min.toDouble() || number>meta->max.toDouble()
               || (meta->type=="spin" && std::floor(number)!=number))
                return fail(QStringLiteral("请检查「%1」，允许范围为 %2～%3。")
                    .arg(meta->label,meta->min.toString(),meta->max.toString()));
            value=meta->type=="spin" ? QVariant(int(number)) : QVariant(number);
        } else if(meta->type=="combo") {
            if(!meta->options.contains(value.toString()))
                return fail(QStringLiteral("「%1」请选择列表中的有效值。").arg(meta->label));
            value=value.toString();
        } else if(meta->type=="check") {
            const QString text=value.toString().trimmed().toLower();
            if(value.metaType()==QMetaType::fromType<bool>()) value=value.toBool();
            else if(text=="true" || text=="1") value=true;
            else if(text=="false" || text=="0") value=false;
            else return fail(QStringLiteral("「%1」必须为开或关。").arg(meta->label));
        } else {
            value=value.toString().trimmed();
            if(value.toString().contains(QChar(0)) || value.toString().contains('\n') || value.toString().contains('\r'))
                return fail(QStringLiteral("「%1」不能包含换行或空字符。").arg(meta->label));
            if(meta->type=="path" && !value.toString().isEmpty()) {
                // 相对路径始终以程序目录为基准，不能依赖启动终端的当前目录。
                value=QDir::cleanPath(QDir(QCoreApplication::applicationDirPath()).absoluteFilePath(
                    QDir::fromNativeSeparators(value.toString())));
                QFileInfo info(value.toString());
                if(info.exists() && (meta->key=="dbPath" ? !info.isFile() : !info.isDir()))
                    return fail(QStringLiteral("「%1」的文件/目录类型不正确。").arg(meta->label));
            }
        }
        normalized.insert(it.key(),value); effective.insert(it.key(),value);
    }
    const auto v=[&](const QString &key)->QVariant {
        if(effective.contains(key)) return effective.value(key);
        for(const auto &meta:defaultSettingMetas()) if(meta.key==key) return meta.defaultValue;
        return {};
    };
    // 无关设置不因历史设备配置阻止保存；仅在修改相关组时重新检查。
    bool power=false,archive=false;
    for(auto it=normalized.cbegin();it!=normalized.cend();++it) {
        power=power || it.key().startsWith("power_supply/");
        archive=archive || it.key().startsWith("archive/");
        if(it.key()=="dbPath" || it.key()=="system_config/report_output_dir" || it.key()=="system_config/testcase_template_dir")
            if(it.value().toString().isEmpty()) return fail(QStringLiteral("文件路径不能为空：%1").arg(it.key()));
    }
    if(power) {
        if(!v("power_supply/simulationEnabled").toBool() && v("power_supply/portName").toString().trimmed().isEmpty())
            return fail(QStringLiteral("实物电源模式必须填写共享电源串口。"));
        const qint64 window=v("power_supply/pollIntervalMs").toLongLong()*v("power_supply/stableSamples").toLongLong();
        if(window>=v("power_supply/readyTimeoutMs").toLongLong())
            return fail(QStringLiteral("到压超时必须大于读压周期×连续稳定次数（%1 ms）。").arg(window));
    }
    if(archive && v("archive/enabled").toBool()) {
        const auto resolved=[](const QString &path) {
            QFileInfo info(QDir::cleanPath(QDir::fromNativeSeparators(path)));
            QString result=info.canonicalFilePath();
            if(result.isEmpty()) {
                QStringList tail; QFileInfo ancestor=info;
                while(!ancestor.exists() && ancestor.absoluteFilePath()!=ancestor.absolutePath()) {
                    tail.prepend(ancestor.fileName()); ancestor=QFileInfo(ancestor.absolutePath());
                }
                result=ancestor.canonicalFilePath();
                if(result.isEmpty()) result=ancestor.absoluteFilePath();
                for(const auto &part:tail) result=QDir(result).filePath(part);
            }
            result=QDir::cleanPath(result);
#ifdef Q_OS_WIN
            result=result.toCaseFolded();
#endif
            return result;
        };
        const QString a=v("archive/directory").toString().trimmed(),b=v("archive/backupDirectory").toString().trimmed();
        if(a.isEmpty() || b.isEmpty()) return fail(QStringLiteral("启用自动归档必须填写归档目录和独立备份目录。"));
        if(!QDir::isAbsolutePath(a) || !QDir::isAbsolutePath(b)) return fail(QStringLiteral("归档和备份目录必须使用绝对路径。"));
        const auto x=resolved(a), y=resolved(b);
        if(x==y || x.startsWith(y.endsWith('/')?y:y+'/') || y.startsWith(x.endsWith('/')?x:x+'/'))
            return fail(QStringLiteral("归档与备份目录不能相同，也不能互相包含。"));
    }
    if(output)*output=normalized;
    if(error)error->clear();
    return true;
}
}
#endif
