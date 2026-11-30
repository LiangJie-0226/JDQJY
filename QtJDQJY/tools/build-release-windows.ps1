# ============================================================
# build-release-windows.ps1 — Windows Release 一键构建 & 打包
#
# 完成以下全流程：
#   qmake → mingw32-make → windeployqt → zip
#
# 使用方法：
#   .\tools\build-release-windows.ps1
#
# 可选参数：
#   -Clean     先清理旧的 build 产物再重新构建
#   -SkipZip   只构建，不打包 zip
# ============================================================
param(
    [switch]$Clean,
    [switch]$SkipZip,
    [string]$QtDir,
    [string]$MingwDir,
    [string]$QtVersion
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

# 内置构建配置
$SUPPORTED_QT_VERSIONS = @("6.8.2", "6.11.0","6.10.2")
$PREFERRED_QT_VERSION = "6.10.2"
$WIN_QT_ROOT  = "D:\Application\Qt"
$PRO_FILE     = Join-Path $PSScriptRoot "..\RelayTesterHost.pro"
$APP_VERSION  = (Select-String -Path $PRO_FILE -Pattern '^VERSION\s*=\s*(.+)$').Matches[0].Groups[1].Value.Trim()

$PROJECT_ROOT = Resolve-Path "$PSScriptRoot\.."
$PLATFORM_BUILD_ROOT = "$PROJECT_ROOT\build\6.10.2"
$PKG_DIR      = $PLATFORM_BUILD_ROOT
$PKG_NAME     = "RelayTesterHost-v$APP_VERSION-win64"
$ZIP_PATH     = "$PKG_DIR\$PKG_NAME.zip"

function Write-Step($n, $msg) { Write-Host "`n[$n] $msg" -ForegroundColor Cyan }
function Write-OK($msg)       { Write-Host "  OK  $msg" -ForegroundColor Green }
function Write-Fail($msg)     { Write-Host "  !!  $msg" -ForegroundColor Red; exit 1 }

function Get-LatestQtVersion {
    param(
        $roots,
        $allowedVersions
    )

    $versions = @()
    foreach ($root in $roots) {
        if (-not (Test-Path $root)) { continue }
        Get-ChildItem -LiteralPath $root -Directory -ErrorAction SilentlyContinue | ForEach-Object {
            if (
                $_.Name -match '^\d+\.\d+\.\d+$' -and
                $_.Name -in $allowedVersions -and
                (Test-Path (Join-Path $_.FullName 'mingw_64\bin\qmake.exe'))
            ) {
                try {
                    $versions += [PSCustomObject]@{
                        Version = [version]$_.Name
                        Name = $_.Name
                    }
                } catch {
                }
            }
        }
    }

    return $versions | Sort-Object Version -Descending | Select-Object -First 1
}

Write-Host "=============================================" -ForegroundColor White
Write-Host "  RelayTesterHost v$APP_VERSION  Windows Release" -ForegroundColor White
Write-Host "  Supported Qt: $($SUPPORTED_QT_VERSIONS -join ', ') | 默认 $PREFERRED_QT_VERSION" -ForegroundColor White
Write-Host "  产物 → $ZIP_PATH" -ForegroundColor White
Write-Host "=============================================" -ForegroundColor White

# ── 定位工具链 ──────────────────────────────────────────
Write-Step 1 "定位工具链..."

# 按优先级搜索 Qt 安装位置：
#   1. 标准路径（aqtinstall 默认，C:\Qt）
#   2. 当前 PATH 中的 qmake
#   3. 常见安装路径扫描
function Find-QtDir {
    param($ver, $candidates)
    foreach ($dir in $candidates) {
        $q = "$dir\$ver\mingw_64\bin\qmake.exe"
        if (Test-Path $q) { return "$dir\$ver\mingw_64" }
    }
    # 最后尝试 PATH 中的 qmake
    $inPath = Get-Command qmake -ErrorAction SilentlyContinue
    if ($inPath) {
        $dir = Split-Path (Split-Path $inPath.Source)
        Write-Host "  (从 PATH 找到 qmake: $dir)" -ForegroundColor Gray
        return $dir
    }
    return $null
}

function Find-MinGW {
    param($candidates)
    foreach ($dir in $candidates) {
        if (Test-Path "$dir\bin\mingw32-make.exe") { return $dir }
    }
    $inPath = Get-Command mingw32-make -ErrorAction SilentlyContinue
    if ($inPath) { return Split-Path (Split-Path $inPath.Source) }
    return $null
}

$qtSearchPaths  = @($WIN_QT_ROOT, "D:\Application\Qt", "C:\Qt", "D:\Qt", "E:\Qt")
$mingwSearchPaths = @(
    "$WIN_QT_ROOT\Tools\mingw1310_64",
    "D:\Application\Qt\Tools\mingw1310_64",
    "C:\Qt\Tools\mingw1310_64"
)

$EnvQtDir = $env:RELAY_QT_DIR
$EnvMingwDir = $env:RELAY_MINGW_DIR
$EnvQtVersion = $env:RELAY_QT_VERSION

$ResolvedQtVersion = if ($QtVersion) { $QtVersion } elseif ($EnvQtVersion) { $EnvQtVersion } else { $PREFERRED_QT_VERSION }
$ResolvedQtDir = if ($QtDir) { $QtDir } elseif ($EnvQtDir) { $EnvQtDir } else { $null }
$ResolvedMingwDir = if ($MingwDir) { $MingwDir } elseif ($EnvMingwDir) { $EnvMingwDir } else { $null }

if ($ResolvedQtVersion -notin $SUPPORTED_QT_VERSIONS) {
    Write-Fail "不支持的 Qt 版本：$ResolvedQtVersion。仅支持：$($SUPPORTED_QT_VERSIONS -join ', ')"
}

if (-not $ResolvedQtDir) {
    $ResolvedQtDir = Find-QtDir -ver $ResolvedQtVersion -candidates $qtSearchPaths
    if (-not $ResolvedQtDir -and -not ($QtVersion -or $EnvQtVersion)) {
        $latestQt = Get-LatestQtVersion -roots $qtSearchPaths -allowedVersions $SUPPORTED_QT_VERSIONS
        if ($latestQt) {
            $ResolvedQtVersion = $latestQt.Name
            $ResolvedQtDir = Find-QtDir -ver $ResolvedQtVersion -candidates $qtSearchPaths
        }
    }
}

if (-not $ResolvedQtDir) {
    Write-Fail "未找到可用的 Qt 6 MinGW 版本！请先安装 Qt，并确认脚本内的 Qt 路径配置正确。"
}

if (-not $ResolvedMingwDir) {
    $ResolvedMingwDir = Find-MinGW -candidates $mingwSearchPaths
}
if (-not $ResolvedMingwDir) {
    Write-Fail "未找到 MinGW！请先安装 MinGW，并确认脚本内的 MinGW 路径配置正确。"
}

Write-OK "Qt     : $ResolvedQtDir"
Write-OK "Qt Ver : $ResolvedQtVersion"
Write-OK "MinGW  : $ResolvedMingwDir"

$env:PATH = "$ResolvedQtDir\bin;$ResolvedMingwDir\bin;" + $env:PATH
$BUILD_DIR = $PLATFORM_BUILD_ROOT

# ── 清理（可选）────────────────────────────────────────
if ($Clean -and (Test-Path $BUILD_DIR)) {
    Write-Step 2 "清理旧构建..."
    Remove-Item $BUILD_DIR -Recurse -Force
    Write-OK "已清理 $BUILD_DIR"
}

# ── qmake ──────────────────────────────────────────────
Write-Step 3 "qmake（生成 Makefile）..."
New-Item -ItemType Directory -Path $BUILD_DIR -Force | Out-Null
Push-Location $BUILD_DIR
try {
    & "$ResolvedQtDir\bin\qmake.exe" "$PROJECT_ROOT\RelayTesterHost.pro" `
        -spec win32-g++ "BUILD_ROOT=$BUILD_DIR" "CONFIG+=release"
    if ($LASTEXITCODE -ne 0) { Write-Fail "qmake 失败" }
    Write-OK "Makefile 生成完成"

    # ── make ──────────────────────────────────────────
    Write-Step 4 "编译（-j$([System.Environment]::ProcessorCount)）..."
    & "$ResolvedMingwDir\bin\mingw32-make.exe" -j([System.Environment]::ProcessorCount) 2>&1 |
        Select-String -Pattern "error:|warning:|Linking|Compiling" | ForEach-Object { "  $_" }
    if ($LASTEXITCODE -ne 0) { Write-Fail "编译失败" }
    Write-OK "编译成功：$BUILD_DIR\RelayTesterHost.exe"
} finally {
    Pop-Location
}

# ── windeployqt ────────────────────────────────────────
Write-Step 5 "windeployqt（打包 Qt 运行时）..."
$deployDir = $BUILD_DIR
if (-not $SkipZip) {
    # 发布目录独立于开发构建目录，避免把运行库、旧压缩包和验证目录混在一起。
    $deployDir = Join-Path $BUILD_DIR ("package-" + [guid]::NewGuid().ToString("N"))
    $caseDir = Join-Path $deployDir "data\testcases"
    New-Item -ItemType Directory -Path $caseDir -Force | Out-Null
    Copy-Item -LiteralPath "$BUILD_DIR\RelayTesterHost.exe" -Destination $deployDir -ErrorAction Stop
    Get-ChildItem -LiteralPath "$PROJECT_ROOT\data\testcases" -Filter "*.xml" -File |
        Copy-Item -Destination $caseDir -ErrorAction Stop
}
# 发布目录始终使用仓库模板，避免把开发机配置打包；SkipZip 保留已有配置。
$settingsDirectory = Join-Path $deployDir 'config'
$settingsOutput = Join-Path $settingsDirectory 'settings.ini'
New-Item -ItemType Directory -Path $settingsDirectory -Force | Out-Null
if (-not (Test-Path -LiteralPath $settingsOutput)) {
    Copy-Item -LiteralPath (Join-Path $PROJECT_ROOT 'config\settings.ini') -Destination $settingsOutput -ErrorAction Stop
}

& "$ResolvedQtDir\bin\windeployqt.exe" `
    --release --no-translations --compiler-runtime `
    --qmldir "$PROJECT_ROOT\resource\qml" `
    "$deployDir\RelayTesterHost.exe" | Out-Null
if ($LASTEXITCODE -ne 0) { Write-Fail "windeployqt 失败" }
Write-OK "Qt 运行时已部署到 $deployDir"

# ── 打包 zip ───────────────────────────────────────────
if (-not $SkipZip) {
    Write-Step 6 "打包 $ZIP_PATH..."
    if (Test-Path $ZIP_PATH) { Remove-Item $ZIP_PATH -Force }

    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $zip = [System.IO.Compression.ZipFile]::Open($ZIP_PATH, 'Create')
    try {
        Get-ChildItem -LiteralPath $deployDir -Recurse -File | ForEach-Object {
            $entry = "RelayTesterHost/" + $_.FullName.Substring($deployDir.Length + 1).Replace('\', '/')
            $null = [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
                $zip, $_.FullName, $entry, 'Optimal')
        }

        # 预建便携目录占位
        $note = [System.Text.Encoding]::UTF8.GetBytes(
            "此目录由程序自动管理。更新程序时只替换 exe 和 dll，此目录保持不动。`r`n")
        foreach ($dir in @("data", "logs", "config")) {
            $e = $zip.CreateEntry("RelayTesterHost/$dir/README.txt")
            $s = $e.Open(); $s.Write($note, 0, $note.Length); $s.Close()
        }
    } finally {
        $zip.Dispose()
    }

    $size = [math]::Round((Get-Item $ZIP_PATH).Length / 1MB, 1)
    $hash = (Get-FileHash $ZIP_PATH -Algorithm SHA256).Hash.ToLower()
    Write-OK "$ZIP_PATH  ($size MB)"
    Write-Host "  SHA256: $hash" -ForegroundColor Gray
}

Write-Host "`n=============================================" -ForegroundColor Green
Write-Host "  构建完成  v$APP_VERSION" -ForegroundColor Green
Write-Host "=============================================" -ForegroundColor Green
