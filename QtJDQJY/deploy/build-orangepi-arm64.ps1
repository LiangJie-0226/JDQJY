param(
    [switch]$BuildImageOnly,
    [switch]$RebuildImage,
    [string]$QtVersion = "6.10.2",
    [int]$Jobs = 4
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

# 香橙派 5 Plus / aarch64 + XFCE(X11)
#
# 版本基线（以源码为准，2026-12-01 核查）：
#   项目实际按 Qt 6.10.2 / MinGW 开发 —— RelayTesterHost.pro 固定 build/6.10.2、
#   tools/build-release-windows.ps1 的 PREFERRED_QT_VERSION=6.10.2、
#   tests/ui/target_wrapper.bat 指向 D:\Application\Qt\6.10.2\mingw_64。
#   源码最低要求 >= 6.8（pragma ComponentBehavior: Bound 需 6.7，
#   MainHeader.qml 的 Popup.popupType 是 6.8 新增属性）。
#
# 交付目标（默认）：Qt 6.10.2 + Ubuntu 24.04 noble (glibc 2.39) + XFCE(X11)。
#   Qt 6.8.2 / 6.9.x / 6.10.x / 6.11.0 的 linux_gcc_arm64 官方包全部基于
#   Ubuntu 24.04，libQt6Gui/Quick/Qml 引用 GLIBC_2.38 与 GLIBCXX_3.4.32，
#   因此板端必须是 noble；jammy (glibc 2.35) 在链接期即失败。
#   => 与源码版本完全一致、Popup.Window 独立窗口弹窗保留、无需改 QML。
#
# 兼容分支（现场若仍是 jammy 镜像才用，产物已按用户要求不再保留）：
#   -QtVersion 6.7.3 -> Debian 11.6 构建的 Qt，配 Ubuntu 22.04 基础镜像；
#   构建时会注释容器内源码副本的 3 处 popupType，弹窗变内嵌 Overlay。
#
# 不源码编译 Qt、不自带私有 glibc，交付纯原生 aarch64 程序。
# patch_qt_tools.py 仅用于宿主 glibc < 2.38 时改写 moc 的 ELF verneed；
# noble (2.39) 下自动跳过。
#
# 用法：
#   .\deploy\build-orangepi-arm64.ps1                    # 默认 Qt 6.10.2 / noble
#   .\deploy\build-orangepi-arm64.ps1 -BuildImageOnly    # 只准备镜像
#   .\deploy\build-orangepi-arm64.ps1 -RebuildImage      # 强制重建镜像
#   .\deploy\build-orangepi-arm64.ps1 -QtVersion 6.7.3   # 仅 jammy 现场回退用

$SUPPORTED_QT_VERSIONS = @("6.10.2", "6.7.3", "6.8.2", "6.11.0")
$QT_TAG = $QtVersion -replace '\.', '-'
$PROJECT_ROOT = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$OUTPUT_DIR = Join-Path $PROJECT_ROOT "build\orangepi-arm64"
$IMAGE_NAME = "relaytester-opi5p-builder-qt$QT_TAG-arm64"
$TEMP_TOOLS_DIR = Join-Path $env:TEMP "relaytesterhost-opi5p-tools"
# 每个 Qt 版本用独立的 Docker 构建上下文：若多个版本的 *.7z 混在同一目录，
# Dockerfile 的 COPY qt-pkgs/ 会把它们一起解包，污染 /opt/Qt。
$CTX_DIR = Join-Path $TEMP_TOOLS_DIR "ctx-$QT_TAG"
$TEMP_DOCKERFILE = Join-Path $CTX_DIR "Dockerfile.opi5p"
$TEMP_BUILD_SH = Join-Path $CTX_DIR "build_opi5p.sh"
$TEMP_PATCH_PY = Join-Path $CTX_DIR "patch_qt_tools.py"
$PLATFORM = "linux/arm64"

# 按 Qt 版本自动选择 arm64 基础镜像与目标 glibc 上限。
# 6.7.3 是唯一基于 Debian 11.6 / glibc <= 2.35 的版本，配 jammy；
# 其余版本全部基于 Ubuntu 24.04，必须配 noble 才能链接与运行。
if ($QtVersion -eq "6.7.3") {
    $BASE_IMAGE   = "arm64v8/ubuntu:22.04"
    $TARGET_OS    = "Ubuntu 22.04 jammy / glibc 2.35"
    $TARGET_GLIBC = "2.35"
    $GLIB_PKG     = "libglib2.0-0"
    $GL_DEV1      = "libgl1-mesa-dev"
    $GL_DEV2      = "libegl1-mesa-dev"
} else {
    $BASE_IMAGE   = "arm64v8/ubuntu:24.04"
    $TARGET_OS    = "Ubuntu 24.04 noble / glibc 2.39"
    $TARGET_GLIBC = "2.39"
    # noble 把 glib 运行时包改名为 libglib2.0-0t64；Qt 6.10 的 qmake/rcc/uic
    # 及 libQt6Core/Gui 都链接 libglib-2.0.so.0，缺了整个工具链起不来。
    $GLIB_PKG     = "libglib2.0-0t64"
    # 链接期需要 libGL.so / libEGL.so：noble 由 libgl-dev / libegl-dev 提供；
    # 只装运行时库 libgl1 / libegl1 会在链接时报 cannot find -lGL。
    $GL_DEV1      = "libgl-dev"
    $GL_DEV2      = "libegl-dev"
}

function Write-Step($n, $msg) { Write-Host "`n[$n] $msg" -ForegroundColor Cyan }
function Write-OK($msg) { Write-Host "  OK  $msg" -ForegroundColor Green }
function Write-Fail($msg) { Write-Host "  !!  $msg" -ForegroundColor Red; exit 1 }

function Resolve-DockerExe {
    $docker = Get-Command docker -ErrorAction SilentlyContinue
    if ($docker) { return $docker.Source }
    $fallback = "C:\Program Files\Docker\Docker\resources\bin\docker.exe"
    if (Test-Path $fallback) {
        $env:PATH = "$(Split-Path $fallback);$env:PATH"
        return $fallback
    }
    throw "Docker not found. Install Docker Desktop with Linux containers enabled."
}

function Write-Utf8NoBom {
    param([string]$Path, [string]$Content)
    $utf8NoBom = New-Object System.Text.UTF8Encoding($false)
    [System.IO.File]::WriteAllText($Path, $Content, $utf8NoBom)
}

$dockerfile = @'
# 阶段 1：在原生 x86_64 侧下载 Qt 的 arm64 二进制。
# QEMU 模拟的 arm64 容器里 aqt 的 HTTPS 下载会异常失败，故先下载解包再 COPY。
FROM --platform=linux/amd64 ubuntu:22.04 AS qt-fetcher
ENV DEBIAN_FRONTEND=noninteractive
ARG QT_VER=__QT_VERSION__
# amd64 阶段默认走 archive.ubuntu.com / security.ubuntu.com，国内常连不上；
# 切清华 ubuntu 镜像（注意这是 x86 源，不是 arm64 用的 ubuntu-ports）。
RUN set -eux; \
    sed -i 's|http://archive.ubuntu.com/ubuntu/|http://mirrors.tuna.tsinghua.edu.cn/ubuntu/|g; s|http://security.ubuntu.com/ubuntu/|http://mirrors.tuna.tsinghua.edu.cn/ubuntu/|g' /etc/apt/sources.list; \
    apt-get -o Acquire::Retries=5 update -qq; \
    apt-get install -y -qq --no-install-recommends p7zip-full; \
    rm -rf /var/lib/apt/lists/*
# Qt 的 7z 包由主机侧 curl 下载后放进构建上下文，避开容器内下载异常。
# 6.7.x 包内带 <ver>/gcc_arm64/ 前缀，6.8+ 为扁平结构，下面统一拍平到 $Q。
COPY qt-pkgs/ /tmp/qtpkg/
RUN set -eux; \
    Q=/opt/Qt/${QT_VER}/gcc_arm64; \
    mkdir -p $Q; \
    for f in /tmp/qtpkg/*.7z; do \
        7z x -y -o$Q "$f" >/dev/null; \
    done; \
    if [ -d "$Q/${QT_VER}/gcc_arm64" ]; then \
        cp -a "$Q/${QT_VER}/gcc_arm64/." "$Q/"; \
        rm -rf "$Q/${QT_VER}"; \
    fi; \
    if ls $Q/libicu*.so* >/dev/null 2>&1; then cp -a $Q/libicu*.so* $Q/lib/; fi; \
    mkdir -p $Q/bin; \
    printf '[Paths]\nPrefix = /opt/Qt/%s/gcc_arm64\n' "${QT_VER}" > $Q/bin/qt.conf; \
    echo "--- Qt root ---"; ls $Q | head -20; \
    echo "--- ICU in lib ---"; ls $Q/lib/libicu*.so* 2>/dev/null | head -5 || true; \
    test -f $Q/bin/qmake

# 阶段 2：arm64 编译环境（基础镜像由 Qt 版本决定：6.7.3 -> jammy，其余 -> noble）
FROM --platform=linux/arm64 __BASE_IMAGE__
ENV DEBIAN_FRONTEND=noninteractive
ARG QT_VER=__QT_VERSION__
# Qt 6.10 的 qmake/rcc/uic 与 libQt6Core/Gui 都链接 libglib-2.0.so.0；
# noble 包名 libglib2.0-0t64，jammy 包名 libglib2.0-0，由脚本按版本注入。
ARG GLIB_PKG=__GLIB_PKG__
ARG GL_DEV1=__GL_DEV1__
ARG GL_DEV2=__GL_DEV2__
SHELL ["/bin/bash", "-o", "pipefail", "-c"]

# arm64 Ubuntu 使用 ubuntu-ports 源；切清华镜像加速。
# 22.04 用 /etc/apt/sources.list，24.04 改用 deb822 的 ubuntu.sources，两者都处理。
RUN set -eux; \
    for f in /etc/apt/sources.list /etc/apt/sources.list.d/ubuntu.sources; do \
        if [ -f "$f" ]; then \
            sed -i 's|http://ports.ubuntu.com/ubuntu-ports/|http://mirrors.tuna.tsinghua.edu.cn/ubuntu-ports/|g' "$f"; \
        fi; \
    done

RUN set -eux; \
    apt-get -o Acquire::Retries=5 update; \
    apt-get install -y --no-install-recommends \
        build-essential python3 ca-certificates curl \
        ${GLIB_PKG} ${GL_DEV1} ${GL_DEV2} \
        libxcb1-dev libxcb-util-dev libxcb-image0-dev libxcb-keysyms1-dev \
        libxcb-icccm4-dev libxcb-render-util0-dev libxcb-randr0-dev \
        libxcb-shape0-dev libxcb-xfixes0-dev libxcb-sync-dev libxcb-glx0-dev \
        libxkbcommon-dev libxkbcommon-x11-dev \
        libfontconfig1-dev libfreetype-dev libx11-dev libxext-dev libxi-dev \
        libxrender-dev libxfixes-dev libdbus-1-dev libsqlite3-dev libcups2-dev \
        libxcb-cursor0 libxkbcommon-x11-0 fonts-noto-cjk \
        patchelf file binutils; \
    rm -rf /var/lib/apt/lists/*

# Qt 运行库与开发头文件由下载阶段直接复制，arm64 模拟环境无需再联网拉包
COPY --from=qt-fetcher /opt/Qt /opt/Qt

# 构建脚本随镜像固化，避免 Windows 单文件挂载在 Docker Desktop 下不稳定
COPY build_opi5p.sh /usr/local/bin/build_opi5p.sh
COPY patch_qt_tools.py /usr/local/bin/patch_qt_tools.py
RUN sed -i 's/\r$//' /usr/local/bin/build_opi5p.sh /usr/local/bin/patch_qt_tools.py && \
    chmod +x /usr/local/bin/build_opi5p.sh

ENV QT_DIR=/opt/Qt/${QT_VER}/gcc_arm64
ENV PATH=${QT_DIR}/bin:$PATH
ENV QT_QPA_PLATFORM=offscreen
WORKDIR /workspace
'@

$dockerfile = $dockerfile.Replace('__QT_VERSION__', $QtVersion).Replace('__BASE_IMAGE__', $BASE_IMAGE).Replace('__GLIB_PKG__', $GLIB_PKG).Replace('__GL_DEV1__', $GL_DEV1).Replace('__GL_DEV2__', $GL_DEV2)

$buildScript = @'
#!/bin/bash
set -euo pipefail
export LC_ALL=C.UTF-8
export LANG=C.UTF-8

SRC_DIR="${SRC_DIR:-/src}"
OUT_DIR="${OUT_DIR:-/output}"
# QEMU 模拟 aarch64 时 qmake -query 会触发 SIGSEGV，
# 因此版本号从 QT_DIR 用 bash 内建参数扩展推导，不调用 qmake -query。
QT_DIR="${QT_DIR:-/opt/Qt/__QT_VERSION__/gcc_arm64}"
QT_VERSION_STR="${QT_DIR%/*}"
QT_VERSION_STR="${QT_VERSION_STR##*/}"
JOBS="${JOBS:-4}"
BUILD_DIR="/workspace/build/release"
APP_DIR="/workspace/appdir/RelayTesterHost"

VERSION=$(grep -m1 '^VERSION' "${SRC_DIR}/RelayTesterHost.pro" | cut -d= -f2 | tr -d ' \r\n')
PKG_NAME="RelayTesterHost-v${VERSION}-linux-arm64-qt${QT_VERSION_STR}"

echo "===================================================="
echo "  RelayTesterHost  香橙派 5 Plus (arm64) 构建"
echo "  架构 : $(uname -m)   $(getconf GNU_LIBC_VERSION)"
echo "  Qt   : ${QT_VERSION_STR}  (${QT_DIR})"
echo "  产物 : ${OUT_DIR}/${PKG_NAME}.tar.gz"
echo "===================================================="

mkdir -p "${BUILD_DIR}"
cd "${BUILD_DIR}"

echo "[1/6] 构建环境准备（Qt host 工具 + QML 兼容性）..."
# Qt 6.8+ 的 moc 引用 GLIBC_2.38 的 __isoc23_sscanf。宿主 glibc >= 2.39（noble）
# 时无需处理；宿主为 jammy(2.35) 时才做等长 ELF verneed 改写。
# getconf 只输出一行；ldd --version | head -1 会因 head 提前关管道使 ldd
# 收到 SIGPIPE，在 set -o pipefail 下让整条赋值语句失败并触发 set -e。
HOST_GLIBC="$(getconf GNU_LIBC_VERSION | awk '{print $NF}')"
if [ "$(printf '%s\n' "2.38" "${HOST_GLIBC}" | sort -V | tail -1)" = "2.38" ]; then
    python3 /usr/local/bin/patch_qt_tools.py "${QT_DIR}/libexec/moc"
else
    echo "  OK  host glibc ${HOST_GLIBC} >= 2.38，moc 无需补丁"
fi
"${QT_DIR}/libexec/moc" --version

# Popup.popupType 是 Qt 6.8 新增属性。默认 Qt 6.10.2 原生支持，无需改动；
# 仅 -QtVersion 6.7.3（jammy 兼容分支）时，对容器内 /src 的源码副本做注释
# （Windows 工作区源码保持不变），弹窗由独立窗口变为内嵌 Overlay。
case "${QT_VERSION_STR}" in
    6.7.*)
        QML_HEADER="${SRC_DIR}/resource/qml/MainHeader.qml"
        if [ -f "${QML_HEADER}" ] && grep -q 'popupType:' "${QML_HEADER}"; then
            sed -i 's|^\([[:space:]]*\)popupType:.*|\1// Qt 6.8+ only: popupType omitted for jammy / Qt 6.7.3|' "${QML_HEADER}"
            echo "  OK  已注释 $(grep -c 'popupType omitted' "${QML_HEADER}") 处 Qt 6.8+ 属性"
        fi
        ;;
    *)
        echo "  OK  Qt ${QT_VERSION_STR} 支持 popupType，无需 QML 预处理"
        ;;
esac

echo "[2/6] qmake ..."
qmake "${SRC_DIR}/RelayTesterHost.pro" "BUILD_ROOT=${BUILD_DIR}" CONFIG+=release

echo "[3/6] make -j${JOBS} ..."
make -j"${JOBS}"

echo "[4/6] 组装便携目录 ..."
rm -rf /workspace/appdir
mkdir -p "${APP_DIR}"/{lib,plugins,qml,data,logs,config}
cp "${BUILD_DIR}/RelayTesterHost" "${APP_DIR}/"

# 默认运行配置随包交付：模板取仓库 config/settings.ini。qmake 也会复制一份到
# BUILD_ROOT/config，但那可能是上次构建留下的现场参数，不能打进发布包。
if [ -f "${SRC_DIR}/config/settings.ini" ]; then
    cp "${SRC_DIR}/config/settings.ini" "${APP_DIR}/config/"
else
    echo "!! 缺少 ${SRC_DIR}/config/settings.ini，发布包将没有默认配置"
    exit 1
fi

# Qt 平台 / 功能插件
for plugin in platforms xcbglintegrations sqldrivers imageformats iconengines networkinformation styles tls generic; do
    if [ -d "${QT_DIR}/plugins/${plugin}" ]; then
        cp -r "${QT_DIR}/plugins/${plugin}" "${APP_DIR}/plugins/"
    fi
done

# QML 模块：项目为 QQuickView + QtQuick.Controls，缺 qml/ 会报 module not installed
if [ -d "${QT_DIR}/qml" ]; then
    cp -r "${QT_DIR}/qml/." "${APP_DIR}/qml/"
fi

# Qt 运行库全量复制：libQt6*、libicu*、libdouble-conversion、libb2 等私有依赖一并带上
cp -a "${QT_DIR}"/lib/*.so* "${APP_DIR}/lib/"

# 运行时数据：.pro 会把 data/testcases/*.xml 复制到 BUILD_ROOT/data/testcases
if [ -d "${BUILD_DIR}/data/testcases" ]; then
    mkdir -p "${APP_DIR}/data"
    cp -r "${BUILD_DIR}/data/testcases" "${APP_DIR}/data/"
elif [ -d "${SRC_DIR}/data/testcases" ]; then
    mkdir -p "${APP_DIR}/data"
    cp -r "${SRC_DIR}/data/testcases" "${APP_DIR}/data/"
fi
if [ -d "${SRC_DIR}/db" ]; then
    cp -r "${SRC_DIR}/db" "${APP_DIR}/"
fi

# 主程序 rpath（.pro 已写 $ORIGIN/lib，这里再兜底）；插件 .so 指向 ../lib
patchelf --set-rpath '$ORIGIN/lib' "${APP_DIR}/RelayTesterHost" || true
find "${APP_DIR}/plugins" -type f -name '*.so*' -exec patchelf --set-rpath '$ORIGIN/../lib' {} \; 2>/dev/null || true

cat > "${APP_DIR}/qt.conf" <<'EOF'
[Paths]
Prefix = .
Libraries = lib
Plugins = plugins
Qml2Imports = qml
Imports = qml
EOF

cat > "${APP_DIR}/run.sh" <<'EOF'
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
EOF
chmod +x "${APP_DIR}/run.sh"

cat > "${APP_DIR}/README.txt" <<'EOF'
RelayTesterHost - 香橙派 5 Plus (aarch64 / __TARGET_OS__ / XFCE)

启动：
  ./run.sh
  QT_DEBUG_PLUGINS=1 ./run.sh         # 插件加载排错
  QT_QUICK_BACKEND=opengl ./run.sh    # 尝试 Mali-G610 硬件渲染
EOF

case "${QT_VERSION_STR}" in
    6.7.*)
        BUILD_NOTES="构建说明：
  本包使用 Qt 6.7.3（Debian 11.6 构建的 arm64 官方二进制），可原生运行于
  Ubuntu 22.04 jammy / glibc 2.35。项目 QML 中的 Popup.popupType（Qt 6.8+
  属性）在打包时对容器内源码副本做了兼容注释，Windows 工作区源码未改动；
  板端弹窗改为内嵌 Overlay 显示。"
        ;;
    *)
        BUILD_NOTES="构建说明：
  本包使用 Qt ${QT_VERSION_STR}（Ubuntu 24.04 构建的 arm64 官方二进制），
  与项目源码基线一致，Popup.Window 独立窗口弹窗完整保留、QML 无需改动。
  目标系统必须是 Ubuntu 24.04 noble / glibc 2.39（或更高），
  Ubuntu 22.04 jammy / glibc 2.35 无法运行本包。"
        ;;
esac
printf '\n%s\n\n' "${BUILD_NOTES}" >> "${APP_DIR}/README.txt"

cat >> "${APP_DIR}/README.txt" <<'EOF'
首次运行前（板端执行）：
  1) 目录可写：程序会在本目录写 config/settings.ini、data/*.db、logs/，
     请确保运行用户对本目录有写权限（勿放在只读挂载或 root 专属目录）。
  2) 程控电源串口（重要）：默认值为 Windows 的 COM9，Linux 下必须改，
     但【不需要改源码】——它是配置项：
     a) 推荐：启动后在「系统设置 → 程控电源 → 共享电源串口」填实际设备，
        例如 /dev/ttyUSB0、/dev/ttyS0（Qt 也接受 ttyUSB0 简写）；空闲时保存生效。
        波特率默认 9600，格式固定 8N1 / 无流控。
     b) 或免界面预置：编辑 config/settings.ini
        [power_supply]
        portName=/dev/ttyUSB0
        simulationEnabled=false
        未接实体程控电源、只做软件联调时把 simulationEnabled 改为 true。
     c) 设备权限： sudo usermod -aG dialout $USER （重新登录生效）
        确认设备： ls -l /dev/ttyUSB* /dev/ttyS*
  3) 中文与 locale：run.sh 会自动把非 UTF-8 的 locale 兜底为 C.UTF-8；
     需要中文界面请安装 fonts-noto-cjk，并使用 UTF-8 locale。
  4) XFCE 桌面一般已自带下列依赖，缺失时执行：
     sudo apt install -y fonts-noto-cjk libxcb-cursor0 libxkbcommon-x11-0 \
         libsm6 libice6 libxcb-xinerama0 libxcb-icccm4 libxcb-image0 \
         libxcb-keysyms1 libxcb-randr0 libxcb-render-util0 libxcb-shape0 \
         libxcb-sync1 libxcb-xfixes0 libxcb-glx0
     # 若报缺 libglib-2.0.so.0：noble 装 libglib2.0-0t64，jammy 装 libglib2.0-0。
     # Qt 6.10 的 libQt6Core/Gui 链接它；XFCE 桌面一般已自带。
  5) 排错： QT_DEBUG_PLUGINS=1 ./run.sh

开机自启（XFCE）：
  在 ~/.config/autostart/ 下新建 relaytester.desktop，Exec 指向本目录 run.sh
EOF

echo "[5/6] 校验 ..."
file "${APP_DIR}/RelayTesterHost"
MISSING=$(ldd "${APP_DIR}/RelayTesterHost" | grep 'not found' || true)
if [ -n "${MISSING}" ]; then
    echo "!! 缺失依赖：${MISSING}"
    exit 1
fi
MAX_GLIBC=$(objdump -T "${APP_DIR}/RelayTesterHost" | grep -o 'GLIBC_[0-9.]*' | sort -Vu | tail -1)
MAXV="${MAX_GLIBC#GLIBC_}"
echo "  最高 GLIBC 依赖  : ${MAX_GLIBC:-none}"
if [ "$(printf '%s\n' "__TARGET_GLIBC__" "${MAXV}" | sort -V | tail -1)" != "__TARGET_GLIBC__" ]; then
    echo "!! 产物依赖高于目标系统 (__TARGET_GLIBC__) 的 glibc：${MAX_GLIBC}，不可交付"
    exit 1
fi
echo "  OK  主程序依赖齐全，glibc 基线符合目标系统 (__TARGET_GLIBC__)"
echo "  QML 模块 .so : $(find "${APP_DIR}/qml" -name '*.so' | wc -l)"
echo "  Qt 运行库    : $(find "${APP_DIR}/lib" -name '*.so*' | wc -l)"

echo "[6/6] 打包 ..."
mkdir -p "${OUT_DIR}"
cd /workspace/appdir
tar -czf "${OUT_DIR}/${PKG_NAME}.tar.gz" RelayTesterHost/
SIZE=$(du -sh "${OUT_DIR}/${PKG_NAME}.tar.gz" | cut -f1)
echo "===================================================="
echo "  完成：${OUT_DIR}/${PKG_NAME}.tar.gz  (${SIZE})"
echo "===================================================="
'@

# Qt 官方 arm64 host 工具在 Ubuntu 24.04 构建；moc 引用 GLIBC_2.38 新增的
# __isoc23_sscanf，jammy(2.35) 的动态链接器在校验 verneed 版本节点时即拒绝加载。
# 下面对等长的 ELF 字符串与 Vernaux 哈希做就地改写，重定向到 jammy 已有的
# sscanf@GLIBC_2.17。仅作用于构建机上的 moc，不进入交付包。
$patchScript = @'
#!/usr/bin/env python3
"""Patch Qt arm64 moc for glibc 2.35 build hosts (Ubuntu 22.04 jammy)."""
import struct
import sys


def elf_hash(name):
    h = 0
    for ch in name.encode():
        h = ((h << 4) + ch) & 0xFFFFFFFF
        g = h & 0xF0000000
        if g:
            h ^= g >> 24
        h &= (~g) & 0xFFFFFFFF
    return h


def patch_moc(path):
    with open(path, "rb") as f:
        data = bytearray(f.read())

    if b"__isoc23_sscanf\x00" not in bytes(data):
        return False

    # 等长替换，不改变任何 ELF 偏移与节区大小
    old_sym = b"__isoc23_sscanf\x00"
    new_sym = b"sscanf\x00" + b"\x00" * (len(old_sym) - 7)
    old_ver = b"GLIBC_2.38\x00"
    new_ver = b"GLIBC_2.17\x00"
    assert len(old_sym) == len(new_sym) and len(old_ver) == len(new_ver)
    assert bytes(data).count(old_sym) == 1
    assert bytes(data).count(old_ver) == 1
    data = bytearray(bytes(data).replace(old_sym, new_sym))
    data = bytearray(bytes(data).replace(old_ver, new_ver))

    # 解析 ELF64 little-endian 节区头，定位 .gnu.version_r 并同步 vna_hash
    e_shoff = struct.unpack_from("<Q", data, 0x28)[0]
    e_shentsize = struct.unpack_from("<H", data, 0x3A)[0]
    e_shnum = struct.unpack_from("<H", data, 0x3C)[0]
    e_shstrndx = struct.unpack_from("<H", data, 0x3E)[0]

    def sh(i):
        o = e_shoff + i * e_shentsize
        _n, _t, _f, _a, offset, size, _l, _i, _al, _e = \
            struct.unpack_from("<IIQQQQIIQQ", data, o)
        return {"name_off": _n, "offset": offset, "size": size}

    shstr = sh(e_shstrndx)

    def sname(n):
        s = shstr["offset"] + n
        e = bytes(data).index(b"\x00", s)
        return data[s:e].decode()

    sections = {}
    for i in range(e_shnum):
        h = sh(i)
        sections[sname(h["name_off"])] = h

    verneed = sections[".gnu.version_r"]
    dynstr = sections[".dynstr"]
    old_hash = elf_hash("GLIBC_2.38")
    new_hash = elf_hash("GLIBC_2.17")

    off, end = verneed["offset"], verneed["offset"] + verneed["size"]
    patched = 0
    while off < end:
        _ver, cnt, _file, aux, nxt = struct.unpack_from("<HHIII", data, off)
        aoff = off + aux
        for _ in range(cnt):
            hval, _flags, _other, nameoff, anext = struct.unpack_from("<IHHII", data, aoff)
            if hval == old_hash:
                struct.pack_into("<I", data, aoff, new_hash)
                s = dynstr["offset"] + nameoff
                nm = bytes(data[s:bytes(data).index(b"\x00", s)]).decode()
                print("    verneed aux '%s': hash %#x -> %#x" % (nm, old_hash, new_hash))
                patched += 1
            if anext == 0:
                break
            aoff += anext
        if nxt == 0:
            break
        off += nxt

    assert patched == 1, "expected exactly 1 hash patch, got %d" % patched
    with open(path, "wb") as f:
        f.write(data)
    return True


if __name__ == "__main__":
    p = sys.argv[1] if len(sys.argv) > 1 else "/opt/Qt/__QT_VERSION__/gcc_arm64/libexec/moc"
    changed = patch_moc(p)
    print("  %s: %s" % ("patched" if changed else "already patched / not needed", p))
'@

$buildScript = $buildScript.Replace('__QT_VERSION__', $QtVersion).Replace('__TARGET_GLIBC__', $TARGET_GLIBC).Replace('__TARGET_OS__', $TARGET_OS)
$patchScript = $patchScript.Replace('__QT_VERSION__', $QtVersion)

Write-Host "=============================================" -ForegroundColor White
Write-Host "  RelayTesterHost / 香橙派 5 Plus arm64 打包" -ForegroundColor White
Write-Host "  Qt: $QtVersion | 目标: aarch64 / $TARGET_OS" -ForegroundColor White
Write-Host "  输出 -> $OUTPUT_DIR" -ForegroundColor White
Write-Host "=============================================" -ForegroundColor White

if ($QtVersion -notin $SUPPORTED_QT_VERSIONS) {
    Write-Fail "不支持的 Qt 版本：$QtVersion。可选：$($SUPPORTED_QT_VERSIONS -join ', ')"
}

try {
    $dockerExe = Resolve-DockerExe
} catch {
    Write-Fail $_.Exception.Message
}

New-Item -ItemType Directory -Force -Path $CTX_DIR | Out-Null
Write-Utf8NoBom -Path $TEMP_DOCKERFILE -Content $dockerfile
Write-Utf8NoBom -Path $TEMP_BUILD_SH -Content $buildScript
Write-Utf8NoBom -Path $TEMP_PATCH_PY -Content $patchScript
New-Item -ItemType Directory -Force -Path $OUTPUT_DIR | Out-Null

# ---- 主机侧下载 Qt 官方 arm64 二进制包 ----
# 容器内 aqt/requests 在本环境会拿到错误响应，改由主机 curl（可断点续传）下载，
# 再作为构建上下文 COPY 进镜像，规避网络不确定性。
$QT_REPOS = @{
    # 6.7.x 仓库是扁平结构（desktop/qt6_673/qt.qt6.673.*），Debian 11.6 构建
    "6.7.3"  = @{
        Dir    = "qt6_673"
        Repo   = "673"
        Prefix = "6.7.3-0-202409200836"
        Suffix = "-Linux-Debian_11_6-GCC-Linux-Debian_11_6-AARCH64.7z"
    }
    # 6.8+ 仓库是嵌套结构（desktop/qt6_682/qt6_682/qt.qt6.682.*），Ubuntu 24.04 构建
    "6.8.2"  = @{
        Dir    = "qt6_682/qt6_682"
        Repo   = "682"
        Prefix = "6.8.2-0-202501260838"
        Suffix = "-Linux-Ubuntu_24_04-GCC-Linux-Ubuntu_24_04-AARCH64.7z"
    }
    "6.11.0" = @{
        Dir    = "qt6_6110/qt6_6110"
        Repo   = "6110"
        Prefix = "6.11.0-0-202603180534"
        Suffix = "-Linux-Ubuntu_24_04-GCC-Linux-Ubuntu_24_04-AARCH64.7z"
    }
    # 项目源码基线：嵌套结构 desktop/qt6_6102/qt6_6102/qt.qt6.6102.*
    "6.10.2" = @{
        Dir    = "qt6_6102/qt6_6102"
        Repo   = "6102"
        Prefix = "6.10.2-0-202601261212"
        Suffix = "-Linux-Ubuntu_24_04-GCC-Linux-Ubuntu_24_04-AARCH64.7z"
    }
}
$repo = $QT_REPOS[$QtVersion]
$qtBase = "https://mirrors.tuna.tsinghua.edu.cn/qt/online/qtsdkrepository/linux_arm64/desktop/$($repo.Dir)"
$suffix = $repo.Suffix
$mainDir = "qt.qt6.$($repo.Repo).linux_gcc_arm64"
$addonDir = "qt.qt6.$($repo.Repo).addons.qtserialport.linux_gcc_arm64"
$downloads = @()
foreach ($n in @("qtbase", "qtdeclarative", "qtsvg", "qttools", "qttranslations", "qtwayland")) {
    $fname = "$($repo.Prefix)$n$suffix"
    $downloads += @{ Name = $fname; Url = "$qtBase/$mainDir/$fname" }
}
$icuName = "$($repo.Prefix)icu-linux-Debian11.6-arm64.7z"
$downloads += @{ Name = $icuName; Url = "$qtBase/$mainDir/$icuName" }
$serialName = "$($repo.Prefix)qtserialport$suffix"
$downloads += @{ Name = $serialName; Url = "$qtBase/$addonDir/$serialName" }

$QT_PKGS_DIR = Join-Path $CTX_DIR "qt-pkgs"
New-Item -ItemType Directory -Force -Path $QT_PKGS_DIR | Out-Null
$curlExe = (Get-Command curl.exe -ErrorAction SilentlyContinue).Source
if (-not $curlExe) { Write-Fail "未找到 curl.exe，无法下载 Qt 包" }
Write-Step 0 "检查 Qt arm64 二进制包（$($downloads.Count) 个，约 300MB）..."
$dlEap = $ErrorActionPreference
$ErrorActionPreference = "Continue"
foreach ($d in $downloads) {
    $dest = Join-Path $QT_PKGS_DIR $d.Name
    if ((Test-Path $dest) -and ((Get-Item $dest).Length -gt 1024)) { continue }
    Write-Host "  下载 $($d.Name) ..." -ForegroundColor Gray
    & $curlExe -fsL --http1.1 --retry 5 --retry-delay 2 --connect-timeout 20 --max-time 900 -o $dest $d.Url *> $null
    $ok = ($LASTEXITCODE -eq 0) -and (Test-Path $dest)
    if ($ok) { $ok = (Get-Item $dest).Length -gt 1024 }
    if (-not $ok) {
        $ErrorActionPreference = $dlEap
        Write-Fail "下载失败：$($d.Name)"
    }
}
$ErrorActionPreference = $dlEap
Write-OK "Qt 包已就绪（$QT_PKGS_DIR）"

# 每次都做增量构建：BuildKit 缓存命中时秒级完成，同时保证镜像内的
# build_opi5p.sh 与本脚本内容同步（否则改了脚本仍沿用旧镜像）。
# native command 的 stderr 在 Stop 模式下会被 PowerShell 当作终止性错误，
# 因此调用 docker 时临时降级为 Continue，并显式检查 $LASTEXITCODE
$prevEap = $ErrorActionPreference
Write-Step 1 "同步 arm64 开发镜像（增量）..."
$buildArgs = @(
    "build", "--platform", $PLATFORM,
    "-f", $TEMP_DOCKERFILE,
    "-t", $IMAGE_NAME,
    "--build-arg", "QT_VER=$QtVersion"
)
if ($RebuildImage) { $buildArgs += "--no-cache" }
$buildArgs += $CTX_DIR
$ErrorActionPreference = "Continue"
& $dockerExe @buildArgs 2>&1
$ErrorActionPreference = $prevEap
if ($LASTEXITCODE -ne 0) { Write-Fail "Docker 镜像构建失败。" }
Write-OK "镜像已就绪：$IMAGE_NAME"

if ($BuildImageOnly) {
    Write-OK "仅构建镜像，跳过编译。"
    exit 0
}

# 本机 Docker Desktop 对 Windows 目录做 -v 挂载会挂起（C:、D: 均如此），
# 因此改用 create/start -> docker cp 源码 -> docker exec 编译 -> docker cp 产物。
$CONTAINER = "relaytester-opi5p-build"
$BUILD_LOG = Join-Path $OUTPUT_DIR ("build-{0}.log" -f (Get-Date -Format "yyyyMMdd-HHmmss"))
$execEap = $ErrorActionPreference
$ErrorActionPreference = "Continue"

Write-Step 2 "创建编译容器..."
& $dockerExe rm -f $CONTAINER *> $null
& $dockerExe create --platform $PLATFORM --name $CONTAINER $IMAGE_NAME sleep infinity *> $null
if ($LASTEXITCODE -ne 0) { $ErrorActionPreference = $execEap; Write-Fail "创建编译容器失败" }
& $dockerExe start $CONTAINER *> $null
if ($LASTEXITCODE -ne 0) { $ErrorActionPreference = $execEap; Write-Fail "启动编译容器失败" }
& $dockerExe exec $CONTAINER /bin/bash -lc "mkdir -p /src /output" *> $null
Write-OK "容器已启动：$CONTAINER"

Write-Step 3 "复制源码（约 2MB，不含 build/）..."
# RelayTesterHost.pro 的 SETTINGS_TEMPLATE = $$PWD/config/settings.ini 在 qmake
# 阶段强制复制，缺了 config/ 会直接报 "Project ERROR: Cannot deploy settings.ini"；
# 发布包里的默认运行配置同样取自这个目录，必须一并复制进容器。
foreach ($item in @("RelayTesterHost.pro", "src", "resource", "data", "db", "config")) {
    $srcPath = Join-Path $PROJECT_ROOT $item
    if (-not (Test-Path -LiteralPath $srcPath)) {
        $ErrorActionPreference = $execEap; Write-Fail "源码缺少必需项：$item"
    }
    & $dockerExe cp $srcPath "${CONTAINER}:/src/" *> $null
    if ($LASTEXITCODE -ne 0) { $ErrorActionPreference = $execEap; Write-Fail "源码复制失败：$item" }
}
Write-OK "源码已就位"

Write-Step 4 "容器内编译 + 打包（QEMU 模拟 arm64，约 15-40 分钟）..."
Write-Host "  日志：$BUILD_LOG" -ForegroundColor Gray
# 容器内脚本输出 UTF-8；Windows PowerShell 5.1 的 [Console]::OutputEncoding
# 默认是 gb2312，native stdout 会被按 GBK 解码，日志与回显中的中文全成乱码。
# 仅在这一条命令期间切到 UTF-8，结束后恢复，避免影响 Write-Host 的中文输出。
$prevConsoleEnc = [Console]::OutputEncoding
try {
    [Console]::OutputEncoding = New-Object System.Text.UTF8Encoding($false)
    & $dockerExe exec -e LC_ALL=C.UTF-8 -e LANG=C.UTF-8 -e SRC_DIR=/src -e OUT_DIR=/output -e QT_DIR=/opt/Qt/$QtVersion/gcc_arm64 -e JOBS=$Jobs $CONTAINER /bin/bash -lc "exec /usr/local/bin/build_opi5p.sh" > $BUILD_LOG 2>&1
} finally {
    [Console]::OutputEncoding = $prevConsoleEnc
}
$runExit = $LASTEXITCODE
$ErrorActionPreference = $execEap
Get-Content -LiteralPath $BUILD_LOG -Tail 40
if ($runExit -ne 0) {
    & $dockerExe rm -f $CONTAINER *> $null
    Write-Fail "arm64 构建失败，详见 $BUILD_LOG"
}

Write-Step 5 "取回产物并清理容器..."
& $dockerExe cp "${CONTAINER}:/output/." $OUTPUT_DIR *> $null
if ($LASTEXITCODE -ne 0) { Write-Fail "产物取回失败" }
& $dockerExe rm -f $CONTAINER *> $null
if (-not (Get-ChildItem -LiteralPath $OUTPUT_DIR -Filter "*.tar.gz" -ErrorAction SilentlyContinue)) {
    Write-Fail "未生成安装包，请检查日志：$BUILD_LOG"
}
Write-OK "产物已写入 $OUTPUT_DIR"

Write-Host "`n=============================================" -ForegroundColor Green
Write-Host "  构建完成" -ForegroundColor Green
Write-Host "  输出目录: $OUTPUT_DIR" -ForegroundColor Green
Get-ChildItem -LiteralPath $OUTPUT_DIR -Filter "*.tar.gz" | Select-Object Name, Length
Write-Host "  板端解压后执行 ./run.sh" -ForegroundColor Green
Write-Host "=============================================" -ForegroundColor Green
