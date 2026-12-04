#!/usr/bin/env bash
# 作者 Liangjie，日期 2026-11-30
# 在香橙派 Ubuntu 22.04 ARM64 上使用已安装的 Qt 编译并生成发布包。
# 由 deploy/build-orangepi-arm64.ps1 在容器中调用，不作为另一套打包入口。
set -euo pipefail
[[ $(uname -m) == aarch64 ]] || { echo '必须在 aarch64 系统中执行。' >&2; exit 1; }
source /etc/os-release
[[ ${ID:-} == ubuntu && ${VERSION_ID:-} == 22.04 ]] || { echo '此脚本面向 Ubuntu 22.04 ARM64。' >&2; exit 1; }
qt_root=${1:?请传入 ARM64 Qt 安装目录}
qt_root=$(cd "$qt_root" && pwd)
qmake="$qt_root/bin/qmake"
[[ -x "$qmake" ]] || { echo "找不到 $qmake" >&2; exit 1; }
for tool in make g++ file ldd tar sha256sum; do command -v "$tool" >/dev/null || { echo "缺少工具：$tool" >&2; exit 1; }; done
qt_version=$("$qmake" -query QT_VERSION)
[[ "$qt_version" == 6.10.2 ]] || { echo '打包版本固定为 Qt 6.10.2，请使用统一入口准备编译镜像。' >&2; exit 1; }
project=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
work=$(mktemp -d "$project/build-orangepi-XXXXXXXX")
build="$work/compile"
payload="$work/RelayTesterHost"
mkdir -p "$build" "$payload"/{lib,plugins,qml,config,data/testcases,data/templates,logs,reports}
export PATH="$qt_root/bin:$PATH"
export LD_LIBRARY_PATH="$qt_root/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
cd "$build"
"$qmake" "$project/RelayTesterHost.pro" "BUILD_ROOT=$build" CONFIG+=release
make -j"${JOBS:-2}"
file "$build/RelayTesterHost" | grep -q 'ARM aarch64' || { echo '产物并非 ARM64，停止打包。' >&2; exit 1; }
cp "$build/RelayTesterHost" "$payload/"
cp "$project/resource/icons/app.png" "$payload/app.png"
# 使用仓库模板，避免把调试机的串口、绝对路径或数据库混入发布包。
cp "$project/config/settings.ini" "$payload/config/"
cp -a "$project/data/testcases/." "$payload/data/testcases/"
cp -a "$project/data/templates/." "$payload/data/templates/"
qt_libs=$("$qmake" -query QT_INSTALL_LIBS)
qt_plugins=$("$qmake" -query QT_INSTALL_PLUGINS)
qt_qml=$("$qmake" -query QT_INSTALL_QML)
test -f "$qt_plugins/platforminputcontexts/libqtvirtualkeyboardplugin.so" && test -f "$qt_qml/QtQuick/VirtualKeyboard/qmldir" || { echo "Qt 虚拟键盘组件缺失，请重新构建 ARM64 编译镜像。" >&2; exit 1; }
cp -a "$qt_plugins/." "$payload/plugins/"
cp -a "$qt_qml/." "$payload/qml/"
# 保留共享库版本链接，并包含 Qt 随附的 ICU 等顶层共享库。
find "$qt_libs" -maxdepth 1 \( -type f -o -type l \) -name '*.so*' -exec cp -a -t "$payload/lib/" {} +
cat > "$payload/qt.conf" <<'EOF'
[Paths]
Prefix=.
Libraries=lib
Plugins=plugins
QmlImports=qml
EOF
cat > "$payload/run.sh" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
app_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
cd "$app_dir"
export LD_LIBRARY_PATH="$app_dir/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export QT_PLUGIN_PATH="$app_dir/plugins"
export QML_IMPORT_PATH="$app_dir/qml"
export QML2_IMPORT_PATH="$app_dir/qml"
# XFCE 默认使用 X11；显式设置仍允许现场覆盖。软件渲染用于规避板载 GPU 驱动差异。
export QT_QPA_PLATFORM="${QT_QPA_PLATFORM:-xcb}"
export QT_IM_MODULE=qtvirtualkeyboard
export QT_QUICK_BACKEND="${QT_QUICK_BACKEND:-software}"
exec "$app_dir/RelayTesterHost" "$@"
EOF
chmod +x "$payload/run.sh"
cat > "$payload/install-desktop.sh" <<'EOF'
#!/usr/bin/env bash
# 作者 Liangjie，日期 2026-12-02
# 在板端确定解压路径和桌面目录，避免把构建机路径写入快捷方式。
set -euo pipefail
if [[ $EUID == 0 ]]; then
    echo '请使用桌面登录用户执行，不要使用 root 或 sudo。' >&2
    exit 1
fi
app_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
desktop_dir=$(xdg-user-dir DESKTOP 2>/dev/null || printf '%s/Desktop' "$HOME")
if [[ -z "$desktop_dir" || "$desktop_dir" == "$HOME" ]]; then
    echo '未配置桌面目录，请先登录 XFCE 桌面。' >&2
    exit 1
fi
mkdir -p "$desktop_dir"
# Desktop Entry 的普通字段与 Exec 字段有不同的转义规则。
desktop_escape() { sed 's/\\/\\\\/g; s/\t/\\t/g; s/\r/\\r/g'; }
exec_path=$(printf '%s' "$app_dir/run.sh" | sed 's/\\/\\\\\\\\/g; s/"/\\\\"/g; s/`/\\\\`/g; s/\$/\\\\$/g; s/%/%%/g')
icon_path=$(printf '%s' "$app_dir/app.png" | desktop_escape)
launcher="$desktop_dir/RelayTesterHost.desktop"
cat > "$launcher" <<DESKTOP
[Desktop Entry]
Version=1.0
Type=Application
Name=RelayTesterHost
Name[zh_CN]=继电器校验仪
Exec=/bin/bash "$exec_path"
Icon=$icon_path
Terminal=false
Categories=Utility;
DESKTOP
chmod +x "$launcher"
if command -v gio >/dev/null 2>&1; then
    gio set "$launcher" metadata::trusted true 2>/dev/null || true
fi
printf '桌面图标已创建：%s\n如出现安全提示，请选择“允许启动”。应用目录移动后需重新执行本脚本。\n' "$launcher"
EOF
chmod +x "$payload/install-desktop.sh"
# 保存依赖检查结果；系统图形驱动和 glibc 由目标系统提供，不从其他系统混拷。
dependencies_ok=true
while IFS= read -r -d '' binary; do
    file -L "$binary" | grep -q ELF || continue
    dependency_text=$(LD_LIBRARY_PATH="$payload/lib" ldd "$binary" 2>&1) || true
    printf '\n%s\n%s\n' "$binary" "$dependency_text" >> "$work/dependencies.log"
    if [[ "$dependency_text" == *'not found'* ]]; then
        printf '依赖缺失：%s\n%s\n' "$binary" "$dependency_text" >&2
        dependencies_ok=false
    fi
done < <(find "$payload" -type f \( -name '*.so*' -o -name RelayTesterHost \) -print0)
$dependencies_ok || { echo "请处理缺失依赖，记录：$work/dependencies.log" >&2; exit 1; }
version=$(sed -n 's/^VERSION[[:space:]]*=[[:space:]]*//p' "$project/RelayTesterHost.pro" | head -1 | tr -d '\r')
archive="$work/RelayTesterHost-v${version}-ubuntu22.04-arm64-qt${qt_version}.tar.gz"
tar -czf "$archive" -C "$work" RelayTesterHost
sha256sum "$archive" > "$archive.sha256"
printf '打包完成：%s\n在 XFCE 桌面终端解压后运行：bash RelayTesterHost/run.sh\n' "$archive"
printf '此结果只表示编译及依赖检查完成，尚需验证界面、触摸、串口及实物通信。\n'
