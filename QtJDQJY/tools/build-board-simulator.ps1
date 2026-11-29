# ============================================================
# build-board-simulator.ps1 — 构建 BoardSimulator（下位机板卡模拟器）
#
# 用法：
#   .\tools\build-board-simulator.ps1
#
# 可选参数：
#   -QtDir    Qt 套件目录（含 bin\qmake.exe）
#   -MingwDir MinGW 目录（含 bin\mingw32-make.exe）
#   -Test     同时构建并运行闭环集成测试 tests\board_simulator
# 不指定时在 D:\Application\Qt 与 C:\Qt 下自动探测最新套件。
#
# 产物：
#   build\6.10.2\BoardSimulator.exe                      与上位机、测试程序同目录
#   build\6.10.2\tools\BoardSimulator\bin\BoardSimulator.exe
#       便携版：自带 Qt 与 MinGW 运行库，不依赖 PATH，可在任意控制台运行或直接双击
# ============================================================
param(
    [string]$QtDir,
    [string]$MingwDir,
    [switch]$Test
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$projectRoot = Resolve-Path (Join-Path $PSScriptRoot "..")
$buildRoot = Join-Path $projectRoot "build\6.10.2"
$proFile = Join-Path $PSScriptRoot "BoardSimulator\BoardSimulator.pro"
$simulatorExe = Join-Path $buildRoot "BoardSimulator.exe"
$portableDir = Join-Path $buildRoot "tools\BoardSimulator\bin"

if (-not $QtDir) {
    $kits = @()
    foreach ($root in @("D:\Application\Qt", "C:\Qt")) {
        if (Test-Path $root) {
            $kits += Get-ChildItem -Path $root -Directory -ErrorAction SilentlyContinue |
                Where-Object { Test-Path (Join-Path $_.FullName "mingw_64\bin\qmake.exe") }
        }
    }
    $kit = $kits |
        Sort-Object { try { [version]$_.Name } catch { [version]"0.0" } } -Descending |
        Select-Object -First 1
    if (-not $kit) { throw "未找到 Qt MinGW 套件，请用 -QtDir 指定" }
    $QtDir = Join-Path $kit.FullName "mingw_64"
}

if (-not $MingwDir) {
    $qtRoot = Split-Path (Split-Path $QtDir -Parent) -Parent
    $mingw = Get-ChildItem -Path (Join-Path $qtRoot "Tools") -Directory -ErrorAction SilentlyContinue |
        Where-Object {
            $_.Name -like "mingw*_64" -and
            (Test-Path (Join-Path $_.FullName "bin\mingw32-make.exe"))
        } |
        Sort-Object Name -Descending |
        Select-Object -First 1
    if (-not $mingw) { throw "未找到 MinGW 工具链，请用 -MingwDir 指定" }
    $MingwDir = $mingw.FullName
}

$env:PATH = "$QtDir\bin;$MingwDir\bin;" + $env:PATH

function Invoke-QmakeBuild($proFile, $buildDir) {
    New-Item -ItemType Directory -Force -Path $buildDir | Out-Null
    Push-Location $buildDir
    try {
        & "$QtDir\bin\qmake.exe" $proFile -spec win32-g++ "CONFIG+=release"
        if ($LASTEXITCODE -ne 0) { throw "qmake failed: $proFile" }
        & "$MingwDir\bin\mingw32-make.exe" -j8
        if ($LASTEXITCODE -ne 0) { throw "build failed: $proFile" }
    } finally {
        Pop-Location
    }
}

# 便携版：复制 exe 并带入 Qt 与 MinGW 运行库，使其不依赖 PATH 中的 Qt。
# 便携版正在运行时 exe 无法覆盖；此时主产物已构建成功，这里只提示并返回 false。
function Publish-PortableCopy {
    New-Item -ItemType Directory -Force -Path $portableDir | Out-Null
    try {
        Copy-Item $simulatorExe $portableDir -Force -ErrorAction Stop
    } catch {
        Write-Warning "便携版正在运行，未能更新：$portableDir\BoardSimulator.exe。请先退出 BoardSimulator.exe 再重新运行本脚本。"
        return $false
    }
    $target = Join-Path $portableDir "BoardSimulator.exe"
    & "$QtDir\bin\windeployqt.exe" --no-plugins --no-translations --no-system-d3d-compiler `
        --no-opengl-sw --compiler-runtime --dir $portableDir $target | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "windeployqt failed" }
    # windeployqt 找不到编译器时会跳过 MinGW 运行库，这里按构建所用工具链补齐。
    foreach ($dll in @("libgcc_s_seh-1.dll", "libstdc++-6.dll", "libwinpthread-1.dll")) {
        if (-not (Test-Path (Join-Path $portableDir $dll))) {
            Copy-Item (Join-Path $MingwDir "bin\$dll") $portableDir
        }
    }
    return $true
}

Write-Host "Qt    : $QtDir"
Write-Host "MinGW : $MingwDir"

Invoke-QmakeBuild $proFile (Join-Path $buildRoot "tools\BoardSimulator")
$portableUpdated = Publish-PortableCopy
Write-Host "OK: $simulatorExe"
if ($portableUpdated) {
    Write-Host "OK: $portableDir\BoardSimulator.exe (portable)"
}

if ($Test) {
    $testPro = Join-Path $projectRoot "tests\board_simulator\board_simulator_test.pro"
    Invoke-QmakeBuild $testPro (Join-Path $buildRoot "tests\board_simulator")
    $env:QT_QPA_PLATFORM = "offscreen"
    & "$buildRoot\board_simulator_test.exe"
    if ($LASTEXITCODE -ne 0) { throw "board_simulator_test failed" }
}
if (-not $portableUpdated) { exit 1 }
