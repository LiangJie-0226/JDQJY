param(
    [switch]$BuildImageOnly,
    [switch]$RebuildImage,
    [string]$QtVersion
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$SUPPORTED_QT_VERSIONS = @("6.8.2", "6.11.0")
$PREFERRED_QT_VERSION = "6.11.0"
$QT_VERSION = if ($QtVersion) { $QtVersion } elseif ($env:RELAY_QT_VERSION) { $env:RELAY_QT_VERSION } else { $PREFERRED_QT_VERSION }
$PROJECT_ROOT = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$OUTPUT_DIR = Join-Path $PROJECT_ROOT "build\linux"
$IMAGE_NAME = "relaytester-ubuntu-builder-qt$($QT_VERSION -replace '\.', '-')"
$TEMP_TOOLS_DIR = Join-Path $env:TEMP "relaytesterhost-ubuntu-tools"
$TEMP_DOCKERFILE = Join-Path $TEMP_TOOLS_DIR "Dockerfile.ubuntu"
$TEMP_BUILD_SH = Join-Path $TEMP_TOOLS_DIR "build_ubuntu.sh"

function Write-Step($n, $msg) { Write-Host "`n[$n] $msg" -ForegroundColor Cyan }
function Write-OK($msg) { Write-Host "  OK  $msg" -ForegroundColor Green }
function Write-Fail($msg) { Write-Host "  !!  $msg" -ForegroundColor Red; exit 1 }

function Resolve-DockerExe {
    $docker = Get-Command docker -ErrorAction SilentlyContinue
    if ($docker) {
        return $docker.Source
    }

    $fallback = "C:\Program Files\Docker\Docker\resources\bin\docker.exe"
    if (Test-Path $fallback) {
        $env:PATH = "$(Split-Path $fallback);$env:PATH"
        return $fallback
    }

    throw "Docker was not found. Install Docker Desktop and enable Linux containers."
}

function Write-Utf8NoBom {
    param(
        [string]$Path,
        [string]$Content
    )

    $utf8NoBom = New-Object System.Text.UTF8Encoding($false)
    [System.IO.File]::WriteAllText($Path, $Content, $utf8NoBom)
}

$dockerfile = @'
FROM ubuntu:22.04
ENV DEBIAN_FRONTEND=noninteractive
ARG QT_VER=__QT_VERSION__
SHELL ["/bin/bash", "-o", "pipefail", "-c"]

RUN set -eux; \
    for attempt in 1 2 3; do \
        apt-get -o Acquire::Retries=5 update && \
        apt-get install -y --fix-missing --no-install-recommends \
            build-essential python3 python3-pip \
            libgl1-mesa-dev \
            libxcb1-dev libxcb-util-dev libxcb-image0-dev \
            libxcb-keysyms1-dev libxcb-icccm4-dev \
            libxcb-render-util0-dev libxcb-randr0-dev \
            libxcb-shape0-dev libxcb-xfixes0-dev \
            libxcb-sync-dev libxcb-glx0-dev \
            libxkbcommon-dev libxkbcommon-x11-dev \
            libfontconfig1-dev libfreetype-dev \
            libx11-dev libxext-dev libxi-dev \
            libxrender-dev libxfixes-dev \
            libegl1-mesa-dev libdbus-1-dev \
            libsqlite3-dev \
            patchelf file binutils && \
        rm -rf /var/lib/apt/lists/* && \
        break; \
        if [ "$attempt" -eq 3 ]; then \
            exit 1; \
        fi; \
        rm -rf /var/lib/apt/lists/*; \
        sleep 5; \
    done

RUN pip3 install --quiet "aqtinstall>=3.1" && \
    aqt install-qt linux desktop ${QT_VER} linux_gcc_64 \
        --outputdir /opt/Qt \
        -m qtserialport qtcharts

ENV QT_DIR=/opt/Qt/${QT_VER}/gcc_64
ENV PATH=${QT_DIR}/bin:$PATH
WORKDIR /workspace
'@

$dockerfile = $dockerfile.Replace('__QT_VERSION__', $QT_VERSION)

$buildScript = @'
#!/bin/bash
set -euo pipefail

SRC_DIR="${SRC_DIR:-/src}"
OUT_DIR="${OUT_DIR:-/output}"
QT_VERSION_STR="${QT_VERSION_STR:-$(qmake -query QT_VERSION)}"
BUILD_DIR="${BUILD_DIR:-/workspace/build/${QT_VERSION_STR}/release}"
APP_DIR="/workspace/appdir/RelayTesterHost"
QT_DIR="${QT_DIR:-$(qmake -query QT_INSTALL_PREFIX)}"

VERSION=$(grep '^VERSION' "${SRC_DIR}/RelayTesterHost.pro" | head -1 | cut -d= -f2 | tr -d ' \r\n')
PKG_NAME="RelayTesterHost-v${VERSION}-linux-x64"

echo "========================================"
echo "  构建 RelayTesterHost v${VERSION} (Linux)"
echo "  Qt : ${QT_DIR}"
echo "  构建目录: ${BUILD_DIR}"
echo "  产物: ${OUT_DIR}/${PKG_NAME}.tar.gz"
echo "========================================"

mkdir -p "${BUILD_DIR}"
cd "${BUILD_DIR}"

echo "[1/4] qmake..."
qmake "${SRC_DIR}/RelayTesterHost.pro" "BUILD_ROOT=${BUILD_DIR}" CONFIG+=release

echo "[2/4] make -j$(nproc)..."
make -j"$(nproc)"

echo "[3/4] 组装便携目录..."
rm -rf /workspace/appdir
mkdir -p "${APP_DIR}"/{lib,plugins,data,logs,config}
cp "${BUILD_DIR}/RelayTesterHost" "${APP_DIR}/"

PLUGINS_TO_COPY=(platforms xcbglintegrations sqldrivers imageformats iconengines networkinformation styles tls generic)
for plugin in "${PLUGINS_TO_COPY[@]}"; do
    SRC_PLUGIN="${QT_DIR}/plugins/${plugin}"
    if [ -d "${SRC_PLUGIN}" ]; then
        cp -r "${SRC_PLUGIN}" "${APP_DIR}/plugins/"
    fi
done

echo "  - 复制 Qt 共享库..."
ldd "${APP_DIR}/RelayTesterHost" \
    | grep -E 'libQt6|libicui|libicudata|libicuuc' \
    | awk '{print $3}' \
    | grep -v '^$' \
    | while read -r lib; do
        REAL_LIB=$(readlink -f "$lib")
        cp -n "$REAL_LIB" "${APP_DIR}/lib/"
        ORIG_NAME=$(basename "$lib")
        REAL_NAME=$(basename "$REAL_LIB")
        if [ "$ORIG_NAME" != "$REAL_NAME" ]; then
            cp -n "$REAL_LIB" "${APP_DIR}/lib/${ORIG_NAME}" 2>/dev/null || true
        fi
    done

patchelf --set-rpath '$ORIGIN/lib' "${APP_DIR}/RelayTesterHost"

cat > "${APP_DIR}/qt.conf" <<'EOF'
[Paths]
Plugins = plugins
EOF

cat > "${APP_DIR}/run.sh" <<'SCRIPT'
#!/bin/bash
DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
export LD_LIBRARY_PATH="$DIR/lib:$LD_LIBRARY_PATH"
exec "$DIR/RelayTesterHost" "$@"
SCRIPT
chmod +x "${APP_DIR}/run.sh"

cat > "${APP_DIR}/README.txt" <<'README'
RelayTesterHost - Linux portable package

Run directly:
  chmod +x RelayTesterHost
  ./RelayTesterHost

If Qt libraries are not found:
  ./run.sh
README

echo "[4/4] 打包..."
mkdir -p "${OUT_DIR}"
cd /workspace/appdir
tar -czf "${OUT_DIR}/${PKG_NAME}.tar.gz" RelayTesterHost/

SIZE=$(du -sh "${OUT_DIR}/${PKG_NAME}.tar.gz" | cut -f1)
echo "========================================"
echo "  完成：${OUT_DIR}/${PKG_NAME}.tar.gz  (${SIZE})"
echo "========================================"
'@

Write-Host "=============================================" -ForegroundColor White
Write-Host "  RelayTesterHost Ubuntu Package Builder" -ForegroundColor White
Write-Host "  Supported Qt: $($SUPPORTED_QT_VERSIONS -join ', ') | 当前 $QT_VERSION" -ForegroundColor White
Write-Host "  输出 → $OUTPUT_DIR" -ForegroundColor White
Write-Host "=============================================" -ForegroundColor White

if ($QT_VERSION -notin $SUPPORTED_QT_VERSIONS) {
    Write-Fail "不支持的 Qt 版本：$QT_VERSION。仅支持：$($SUPPORTED_QT_VERSIONS -join ', ')"
}

try {
    $dockerExe = Resolve-DockerExe
} catch {
    Write-Fail $_.Exception.Message
}

New-Item -ItemType Directory -Force -Path $TEMP_TOOLS_DIR | Out-Null
Write-Utf8NoBom -Path $TEMP_DOCKERFILE -Content $dockerfile
Write-Utf8NoBom -Path $TEMP_BUILD_SH -Content $buildScript
New-Item -ItemType Directory -Force -Path $OUTPUT_DIR | Out-Null

$imageExists = $false
& $dockerExe image inspect $IMAGE_NAME *> $null
if ($LASTEXITCODE -eq 0) {
    $imageExists = $true
}

if ($BuildImageOnly -or $RebuildImage -or -not $imageExists) {
    Write-Step 1 "构建 Docker 镜像..."
    $buildArgs = @(
        "build",
        "-f", $TEMP_DOCKERFILE,
        "-t", $IMAGE_NAME,
        "--build-arg", "QT_VER=$QT_VERSION"
    )

    if ($RebuildImage) {
        $buildArgs += "--no-cache"
    }

    $buildArgs += $TEMP_TOOLS_DIR
    & $dockerExe @buildArgs
    if ($LASTEXITCODE -ne 0) {
        Write-Fail "Docker 镜像构建失败。"
    }
    Write-OK "Docker 镜像已就绪"
}

if ($BuildImageOnly) {
    exit 0
}

Write-Step 2 "在 Ubuntu 容器内编译打包..."
$runArgs = @(
    "run", "--rm",
    "-v", "${PROJECT_ROOT}:/src:ro",
    "-v", "${OUTPUT_DIR}:/output",
    "-v", "${TEMP_BUILD_SH}:/tmp/build_ubuntu.sh:ro",
    "-e", "SRC_DIR=/src",
    "-e", "OUT_DIR=/output",
    $IMAGE_NAME,
    "/bin/bash", "-lc",
    "tr -d '\r' < /tmp/build_ubuntu.sh > /tmp/run_build_ubuntu.sh && chmod +x /tmp/run_build_ubuntu.sh && exec /bin/bash /tmp/run_build_ubuntu.sh"
)

& $dockerExe @runArgs
if ($LASTEXITCODE -ne 0) {
    Write-Fail "Ubuntu 包构建失败。"
}

Write-Host "`n=============================================" -ForegroundColor Green
Write-Host "  构建完成" -ForegroundColor Green
Write-Host "  输出目录: $OUTPUT_DIR" -ForegroundColor Green
Get-ChildItem -LiteralPath $OUTPUT_DIR -Filter "*.tar.gz" | Select-Object Name, Length
Write-Host "=============================================" -ForegroundColor Green
