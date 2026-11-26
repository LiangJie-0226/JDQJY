#pragma once
#include "ConfigPaths.h"
#include <QByteArray>
#include <QCoreApplication>
#include <QFile>
#include <QList>
#include <QSet>
#include <QString>
#include <cmath>
#include <stdexcept>
#include <string>

namespace DataCollectConfigDetail {
/** @brief INI的一个顶层键值对（已去空白与成对引号）。 */
struct Entry {
    QString name;
    QString value;
};
/** @brief 去除成对的单双引号。 */
inline QString unquote(QString s) {
    if (s.size() >= 2 && ((s.startsWith('"') && s.endsWith('"')) || (s.startsWith('\'') && s.endsWith('\''))))
        s = s.mid(1, s.size() - 2);
    return s;
}
/** @brief 解析顶层 键=值 列表：跳过空行与;/#注释，拒绝分组与无效行。
 * @throws std::runtime_error 含分组、缺少等号等语法错误。 */
inline QList<Entry> parseIni(const QByteArray& text) {
    QList<Entry> entries;
    int start = 0;
    while (start <= text.size()) {
        int end = text.indexOf('\n', start);
        if (end == -1) end = text.size();
        const QString line = QString::fromUtf8(text.mid(start, end - start)).trimmed();
        start = end + 1;
        if (line.isEmpty() || line.startsWith(';') || line.startsWith('#')) continue;
        if (line.startsWith('[')) throw std::runtime_error("config.ini不支持分组，仅允许顶层 键=值");
        const int eq = line.indexOf('=');
        if (eq <= 0) throw std::runtime_error("config.ini行格式无效（应为 键=值）：" + line.toStdString());
        entries.append(Entry{line.left(eq).trimmed(), unquote(line.mid(eq + 1).trimmed())});
    }
    return entries;
}
}

/** @brief 数据采集配置：EXE旁data/config.ini的顶层 键=值（对应C#控制台版的AcquisitionOptions.cs）。
 * 重复项、未知项、类型不符或取值越界均拒绝；缺失项按默认值。 */
struct DataCollectConfig {
    QString appTitle = QStringLiteral("RelayTool");
    QString deviceAlias;                   ///< JYDM中配置的设备别名，AI与DI共用
    double sampleRate = 10240;             ///< AI每通道采样率（S/s），范围(0,200000]
    double range = 10;                     ///< AI双极性量程（V），仅支持0.5、1、5、10
    double durationSeconds = 0;            ///< 采集时长（秒）；0表示持续到手动停止
    int blockSize = 1024;                  ///< 每通道每块的读取点数
    int digitalPollMilliseconds = 100;     ///< 两次DI轮询之间的最小间隔毫秒数

    /** @brief 读取EXE旁data/config.ini并校验，不访问硬件。
     * @return 通过校验的配置。 @throws std::runtime_error 文件缺失、语法无效、项重复/未知/类型不符或取值非法。 */
    static DataCollectConfig load() {
        // 读取EXE旁data/config.ini，不合并其他配置来源。
        QFile file(ConfigPaths::filePath(QStringLiteral("config.ini")));
        if (!file.open(QIODevice::ReadOnly)) throw std::runtime_error("无法打开data/config.ini");
        QByteArray text = file.readAll();
        if (text.startsWith("\xEF\xBB\xBF")) text.remove(0, 3); // 去UTF-8 BOM
        const QList<DataCollectConfigDetail::Entry> entries = DataCollectConfigDetail::parseIni(text);
        // INI惯例是重复键取后者，这里显式拒绝，避免配置被静默覆盖。
        QSet<QString> seen;
        for (const auto& entry : entries) {
            if (seen.contains(entry.name)) throw std::runtime_error("重复配置项：" + entry.name.toStdString());
            seen.insert(entry.name);
        }
        // 禁止未知项：拼写错误的配置项直接报错，而不是落回默认值继续运行。
        static const QList<QString> known = {"AppTitle", "DeviceAlias", "SampleRate", "Range", "DurationSeconds", "BlockSize", "DigitalPollMilliseconds"};
        for (const auto& entry : entries)
            if (!known.contains(entry.name)) throw std::runtime_error("未知配置项：" + entry.name.toStdString());
        const auto find = [&](const char* name) -> const QString* {
            for (const auto& entry : entries)
                if (entry.name == QLatin1String(name)) return &entry.value;
            return nullptr;
        };
        const auto number = [&](const char* name, double fallback) {
            const QString* value = find(name);
            if (!value) return fallback;
            bool ok = false;
            const double v = value->toDouble(&ok);
            if (!ok || !std::isfinite(v)) throw std::runtime_error(std::string(name) + "须为数值。");
            return v;
        };
        DataCollectConfig o;
        if (const QString* title = find("AppTitle"); title && !title->trimmed().isEmpty()) o.appTitle = title->trimmed().left(128);
        if (const QString* alias = find("DeviceAlias")) o.deviceAlias = *alias;
        o.sampleRate = number("SampleRate", o.sampleRate);
        o.range = number("Range", o.range);
        o.durationSeconds = number("DurationSeconds", o.durationSeconds);
        const double blockSize = number("BlockSize", o.blockSize);
        const double pollMilliseconds = number("DigitalPollMilliseconds", o.digitalPollMilliseconds);
        // 校验顺序与消息沿用C#版Validate。
        if (o.deviceAlias.trimmed().isEmpty()) throw std::runtime_error("请填写JYDM中配置的DeviceAlias。");
        if (!std::isfinite(o.sampleRate) || o.sampleRate <= 0 || o.sampleRate > 200000) throw std::runtime_error("SampleRate须在0～200000之间（不含0）。");
        if (o.range != 0.5 && o.range != 1 && o.range != 5 && o.range != 10) throw std::runtime_error("Range仅支持0.5、1、5、10。");
        if (!std::isfinite(o.durationSeconds) || o.durationSeconds < 0) throw std::runtime_error("DurationSeconds须为非负有限数。");
        if (blockSize < 1 || blockSize > 200000 || std::floor(blockSize) != blockSize) throw std::runtime_error("BlockSize须在1～200000之间。");
        if (pollMilliseconds < 1 || pollMilliseconds > 60000 || std::floor(pollMilliseconds) != pollMilliseconds) throw std::runtime_error("DigitalPollMilliseconds须在1～60000之间。");
        o.blockSize = int(blockSize);
        o.digitalPollMilliseconds = int(pollMilliseconds);
        return o;
    }
};
