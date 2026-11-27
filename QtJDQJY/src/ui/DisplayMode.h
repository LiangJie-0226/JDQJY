/** @file DisplayMode.h @brief 上位机显示密度设置。作者 Liangjie，2026-11-26。 */
#ifndef DISPLAYMODE_H
#define DISPLAYMODE_H

#include "util/Settings.h"
#include <QInputDevice>

namespace DisplayMode {

inline QString current()
{
    return Settings::instance()->value(QStringLiteral("ui/displayMode"),
                                       QStringLiteral("auto")).toString();
}

inline bool touchEnabled()
{
    const QString mode = current();
    if (mode == QStringLiteral("touch"))
        return true;
    if (mode == QStringLiteral("desktop"))
        return false;
    for (const QInputDevice *device : QInputDevice::devices()) {
        if (device->type() == QInputDevice::DeviceType::TouchScreen)
            return true;
    }
    return false;
}

}

#endif
