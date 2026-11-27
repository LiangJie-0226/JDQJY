// 作者 Liangjie，2026-11-26。仅在系统报告键盘占用区域时收缩表单。
import QtQuick

QtObject {
    property Item target
    property bool enabled: true
    property real minimumVisibleHeight: 160
    property rect bounds: {
        if (!target || !Qt.inputMethod.visible)
            return Qt.rect(0, 0, 0, 0)
        const windowBounds = Qt.inputMethod.keyboardRectangle
        const topLeft = target.mapFromItem(null, windowBounds.x, windowBounds.y)
        return Qt.rect(topLeft.x, topLeft.y, windowBounds.width, windowBounds.height)
    }
    readonly property real inset: {
        if (!enabled || !target || bounds.height <= 0 || bounds.width <= 0
            || bounds.x >= target.width || bounds.x + bounds.width <= 0
            || bounds.y >= target.height || bounds.y + bounds.height <= 0)
            return 0
        return Math.min(Math.max(0, target.height - bounds.y),
                        Math.max(0, target.height - minimumVisibleHeight))
    }

    function reveal(field, viewport, region) {
        if (!field || !viewport || viewport.height <= 0)
            return
        const top = field.mapToItem(viewport.contentItem, 0, region?.y ?? 0).y
        const bottom = top + (region?.height ?? field.height)
        const maximum = viewport.originY + Math.max(0, viewport.contentHeight - viewport.height)
        if (top < viewport.contentY)
            viewport.contentY = Math.max(viewport.originY, top)
        else if (bottom > viewport.contentY + viewport.height)
            viewport.contentY = Math.min(maximum, bottom - viewport.height)
    }
}
