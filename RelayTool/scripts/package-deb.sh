#!/bin/bash
# RelayTool 香橙派（arm64）打包脚本：在香橙派板上运行，产出可 dpkg -i 安装的 .deb
# 布局：/opt/gsdsas（程序+自带Qt运行库，目标机零Qt依赖）+ systemd 开机自启 + 桌面项
#
# 板上一次性环境（Debian 12/13，arm64；QuickControls2/Concurrent 无独立-dev包，头文件随 base/declarative）：
#   sudo apt update
#   sudo apt install -y g++ make qt6-base-dev qt6-declarative-dev qt6-l10n-tools \
#        qml6-module-qtquick-controls qml6-module-qtquick-templates qml6-module-qtquick-layouts \
#        qml6-module-qtquick-window qml6-module-qtqml-workerscript qml6-module-qt-labs-folderlistmodel \
#        binutils dpkg-dev
# 打包：  chmod +x scripts/package-deb.sh && ./scripts/package-deb.sh [版本号]
# 安装：  sudo apt install ./gsdsas-tool_<版本>_arm64.deb   （或 dpkg -i）
# 验证：  systemctl status gsdsas ；屏幕应全屏启动 RelayTool
# Windows 上打包：无需本脚本，直接跑 scripts/package-deb.ps1（Docker arm64 容器，产物同）
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
VERSION="${1:-1.0.0}"
ARCH="$(dpkg --print-architecture)"          # arm64 / armhf 自适应
NAME="gsdsas-tool"
INSTALL_DIR="/opt/gsdsas"
QT_QPA_PLATFORM_DEFAULT="eglfs"              # 触屏整机直渲全屏；带桌面改 xcb，无 GPU 板改 linuxfb

# ---------- 1. 板上编译 ----------
echo "== [1/4] 构建 =="
cd "$ROOT"
QMAKE="$(command -v qmake6 || command -v qmake)"
"$QMAKE" RelayTool.pro
make -j"$(nproc)" -s
BIN_DIR="$ROOT/build/Desktop_Qt_6_10_2_MinGW_64_bit-Debug/bin"   # .pro 固定输出目录（路径为正斜杠，Linux 可用）
BIN="$BIN_DIR/RelayTool"
[ -f "$BIN" ] || { echo "构建产物缺失：$BIN"; exit 1; }

# ---------- 2. 组装安装树 ----------
echo "== [2/4] 组装安装树（自带 Qt 运行库） =="
STAGE="$(mktemp -d)/${NAME}_${VERSION}_${ARCH}"
trap 'rm -rf "$(dirname "$STAGE")"' EXIT
APP="$STAGE$INSTALL_DIR"
mkdir -p "$APP/lib" "$APP/data"

cp "$BIN" "$APP/"
[ -f "$ROOT/data/config.ini" ] && cp "$ROOT/data/config.ini" "$APP/data/"

# Qt 插件与 QML 模块目录（platforms/imageformats/QtQuick 全套）
QT_PLUGINS="$("$QMAKE" -query QT_INSTALL_PLUGINS)"
QT_QML="$("$QMAKE" -query QT_INSTALL_QML)"
mkdir -p "$APP/lib/plugins" "$APP/lib/qml"
for dir in platforms imageformats iconengines wayland-graphics-integration-client; do
    [ -d "$QT_PLUGINS/$dir" ] && cp -a "$QT_PLUGINS/$dir" "$APP/lib/plugins/"
done
cp -a "$QT_QML/QtQuick" "$QT_QML/QtQml" "$QT_QML/QtCore" "$APP/lib/qml/" 2>/dev/null || true
[ -d "$QT_QML/QtQuick/Controls" ] || { echo "QtQuick Controls 模块缺失，请安装 qt6-quickcontrols2-dev"; exit 1; }
# Qt6 翻译（中英文切换）
mkdir -p "$APP/lib/translations"
cp -a "$("$QMAKE" -query QT_INSTALL_TRANSLATIONS)/"*.qm "$APP/lib/translations/" 2>/dev/null || true

# 递归收集 ELF 依赖（含插件/QML 内 so）到 lib/，跳过目标机必有的基础 libc
collect_deps() {  # $1=待扫描目录
    local changed=1
    while [ "$changed" = 1 ]; do
        changed=0
        for so in $(find "$1" -name '*.so*' -o -name 'RelayTool' | sort); do
            while read -r lib; do
                base="$(basename "$lib")"
                [ -f "$APP/lib/$base" ] && continue
                case "$base" in
                    libc.so*|libm.so*|libdl.so*|libpthread.so*|librt.so*|ld-linux*|libgcc_s.so*|libstdc++.so*) ;;
                    *) cp -L "$lib" "$APP/lib/" && changed=1 ;;
                esac
            done < <(LD_LIBRARY_PATH="$APP/lib" ldd "$so" 2>/dev/null | awk '{print $3}' | grep -v '^$' || true)
        done
    done
}
collect_deps "$APP"

# 启动包装：优先用自带库与插件，触屏直渲
cat > "$APP/run.sh" <<EOF
#!/bin/bash
cd "$INSTALL_DIR"
export LD_LIBRARY_PATH="$INSTALL_DIR/lib:\$LD_LIBRARY_PATH"
export QT_PLUGIN_PATH="$INSTALL_DIR/lib/plugins"
export QML2_IMPORT_PATH="$INSTALL_DIR/lib/qml"
export QT_QPA_PLATFORM="\${QT_QPA_PLATFORM:-$QT_QPA_PLATFORM_DEFAULT}"
# 触屏输入（按实际屏幕调整或删除；eglfs 下 inputomain 走 libinput 自动识别）
export QT_QPA_EGLFS_PHYSICAL_WIDTH=155
export QT_QPA_EGLFS_PHYSICAL_HEIGHT=86
exec "$INSTALL_DIR/RelayTool"
EOF
chmod +x "$APP/run.sh"

# ---------- 3. Debian 控制文件 / systemd / 桌面项 ----------
echo "== [3/4] 控制文件与服务 =="
mkdir -p "$STAGE/DEBIAN" "$STAGE/etc/systemd/system" "$STAGE/usr/share/applications"

cat > "$STAGE/DEBIAN/control" <<EOF
Package: $NAME
Version: $VERSION
Architecture: $ARCH
Maintainer: liangjie <280154493@qq.com>
Section: utils
Priority: optional
Depends: libgl1, libglib2.0-0, libinput10, fontconfig, fonts-dejavu-core
Description: GSDSAS 数据采集触屏终端 (JY5323/RelayTool)
 32通道模拟量+16通道开关量采集界面；/opt/gsdsas 自带 Qt 运行库，
 systemd 开机全屏自启（$QT_QPA_PLATFORM_DEFAULT）。
Installed-Size: $(du -sk "$STAGE" | cut -f1)
EOF

cat > "$STAGE/etc/systemd/system/gsdsas.service" <<EOF
[Unit]
Description=RelayTool 采集终端（开机全屏自启）
After=network.target

[Service]
Type=simple
WorkingDirectory=$INSTALL_DIR
Environment=QT_QPA_PLATFORM=$QT_QPA_PLATFORM_DEFAULT
ExecStart=$INSTALL_DIR/run.sh
Restart=always
RestartSec=3
# 触屏整机建议保留；调试期注释 Restart 并改 ExecStart 前加 xterm 可交互排查

[Install]
WantedBy=multi-user.target
EOF

cat > "$STAGE/DEBIAN/postinst" <<EOF
#!/bin/bash
systemctl daemon-reload
systemctl enable --now gsdsas.service
EOF

cat > "$STAGE/DEBIAN/prerm" <<EOF
#!/bin/bash
systemctl disable --now gsdsas.service
EOF
chmod +x "$STAGE/DEBIAN/postinst" "$STAGE/DEBIAN/prerm"

cat > "$STAGE/usr/share/applications/gsdsas.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=RelayTool 采集终端
Exec=$INSTALL_DIR/run.sh
Icon=$INSTALL_DIR/data/app.png
Terminal=false
Categories=Utility;
EOF

# ---------- 4. 打包 ----------
echo "== [4/4] dpkg-deb =="
OUT="$ROOT/build/installer"
mkdir -p "$OUT"
dpkg-deb --build -Zxz "$STAGE" "$OUT/${NAME}_${VERSION}_${ARCH}.deb"
echo "完成：$OUT/${NAME}_${VERSION}_${ARCH}.deb （$(du -h "$OUT/${NAME}_${VERSION}_${ARCH}.deb" | cut -f1)）"
