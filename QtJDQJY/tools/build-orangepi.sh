#!/usr/bin/env bash
# 作者 Liangjie，日期 2026-11-30
# 在香橙派 Ubuntu 22.04 ARM64 上使用已安装的 Qt 编译并生成发布包。
# 用法：bash tools/build-orangepi.sh /opt/Qt/6.8.2/gcc_arm64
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
[[ "$qt_version" == 6.* ]] && [[ $(printf '%s\n' 6.8.0 "$qt_version" | sort -V | head -1) == 6.8.0 ]] || { echo '请使用 Qt 6.8 或更新的 Qt 6。' >&2; exit 1; }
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
# 使用仓库模板，避免把调试机的串口、绝对路径或数据库混入发布包。
cp "$project/config/settings.ini" "$payload/config/"
cp -a "$project/data/testcases/." "$payload/data/testcases/"
cp -a "$project/data/templates/." "$payload/data/templates/"
qt_libs=$("$qmake" -query QT_INSTALL_LIBS)
qt_plugins=$("$qmake" -query QT_INSTALL_PLUGINS)
qt_qml=$("$qmake" -query QT_INSTALL_QML)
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
export QT_QUICK_BACKEND="${QT_QUICK_BACKEND:-software}"
exec "$app_dir/RelayTesterHost" "$@"
EOF
chmod +x "$payload/run.sh"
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
archive="$work/RelayTesterHost-v${version}-ubuntu22.04-arm64.tar.gz"
tar -czf "$archive" -C "$work" RelayTesterHost
sha256sum "$archive" > "$archive.sha256"
printf '打包完成：%s\n在 XFCE 桌面终端解压后运行：bash RelayTesterHost/run.sh\n' "$archive"
printf '此结果只表示编译及依赖检查完成，尚需验证界面、触摸、串口及实物通信。\n'
