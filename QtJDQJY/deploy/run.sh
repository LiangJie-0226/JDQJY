#!/bin/bash
# 香橙派 5 Plus / aarch64 Linux / XFCE(X11)
DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
export LD_LIBRARY_PATH="$DIR/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export QT_QPA_PLATFORM_PLUGIN_PATH="$DIR/plugins/platforms"
export QML2_IMPORT_PATH="$DIR/qml"
export QT_QPA_PLATFORM="${QT_QPA_PLATFORM:-xcb}"
# Qt 要求 UTF-8 locale。若会话是纯 C / POSIX，退回 glibc 自带的 C.UTF-8，
# 否则 Qt 会打印 locale 警告，中文也可能显示异常；已设 zh_CN.UTF-8 等则原样保留。
case "${LC_ALL:-${LANG:-C}}" in
    *UTF-8*|*utf-8*|*UTF8*|*utf8*) ;;
    *) export LC_ALL=C.UTF-8 ;;
esac
# Mali-G610 闭源驱动 EGL 路径未验证，默认软件渲染保证可用；
# 需 GPU 加速时： QT_QUICK_BACKEND=opengl ./run.sh
export QT_QUICK_BACKEND="${QT_QUICK_BACKEND:-software}"
cd "$DIR"
exec "$DIR/RelayTesterHost" "$@"
