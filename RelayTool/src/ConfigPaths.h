#pragma once
#include <QCoreApplication>
#include <QDir>
#include <QFile>

namespace ConfigPaths {
// Keep existing data files authoritative; copy legacy files only on first migration.
inline QString filePath(const QString& name) {
    const QString root=QCoreApplication::applicationDirPath();
    const QString directory=root+QStringLiteral("/data");
    if(!QDir().mkpath(directory)) return directory+QLatin1Char('/')+name;
    const QString target=directory+QLatin1Char('/')+name;
    const QString legacy=root+QLatin1Char('/')+name;
    if(!QFile::exists(target) && QFile::exists(legacy)) QFile::copy(legacy,target);
    return target;
}
}
