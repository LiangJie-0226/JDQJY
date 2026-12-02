# ============================================================
# run.ps1 — 启动 BoardSimulator（下位机板卡模拟器）
#
# 作者 Liangjie，日期 2026-12-02
# 默认先增量编译再运行，无需预先在 Qt Creator 中构建。
#
# 用法：
#   .\run.ps1                         模拟 1~8 号全部板卡，连接 127.0.0.1:6000
#   .\run.ps1 -Boards 3               只模拟 1~3 号板卡
#   .\run.ps1 -Port 6100              连接其它端口
#   .\run.ps1 -SimulatorArguments --metrics,--hex
#                                     其余参数原样传给模拟器
#   双击 run.cmd 等同于 .\run.ps1
#
# 先启动上位机（RelayTesterHost）并登录，再运行本脚本；模拟器会打开自己的控制台窗口，
# 在那个窗口里输入 help 查看控制命令。
#
# 程序位置：默认在 tools\BoardSimulator\build\script-release 内构建。
# 指定 -ExePath 时仅运行该文件，不重新编译。
#
# 可选参数：
#   -ExePath            直接指定 BoardSimulator.exe
#   -QtRoot             Qt 版本目录（如 C:\Qt\6.12.1）。exe 旁边没有 Qt 运行库时，
#                       为本次启动把 Qt 和 MinGW 的 bin 加进 PATH；不指定时自动探测
#   -Boards  -Port  -HostAddress  -SimulatorArguments   见上
# ============================================================
param(
    [string]$Boards = '8',
    [int]$Port = 0,
    [string]$HostAddress = '',
    [string[]]$SimulatorArguments = @(),
    [string]$ExePath = '',
    [string]$QtRoot = ''
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

# ---- 找到模拟器程序 --------------------------------------------------------
$executable = $ExePath
$buildSimulator = -not $ExePath
$simulatorRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$buildDirectory = Join-Path $simulatorRoot 'build\script-release'
if (-not $executable) {
    $executable = Join-Path $buildDirectory 'release\BoardSimulator.exe'
}
if (-not $buildSimulator -and -not (Test-Path $executable)) { throw "指定的模拟器程序不存在：$executable" }
$exeDirectory = Split-Path $executable -Parent

# ---- 运行库搜索路径 --------------------------------------------------------
# exe 旁边没有 Qt 运行库时（Qt Creator 或构建脚本直接构建的情况），只对本次启动补上 PATH。
if ($buildSimulator -or -not (Test-Path (Join-Path $exeDirectory 'Qt6Core.dll'))) {
    if (-not $QtRoot) {
        $kits = @()
        foreach ($base in @('D:\Application\Qt', 'C:\Qt')) {
            if (Test-Path $base) {
                $kits += Get-ChildItem -Path $base -Directory -ErrorAction SilentlyContinue |
                    Where-Object { Test-Path (Join-Path $_.FullName 'mingw_64\bin\qmake.exe') }
            }
        }
        $kit = $kits |
            Sort-Object @{Expression={ $_.Name -eq '6.10.2' };Descending=$true}, @{Expression={ try { [version]$_.Name } catch { [version]'0.0' } };Descending=$true} |
            Select-Object -First 1
        if (-not $kit) { throw 'exe 旁边没有 Qt 运行库，且未找到 Qt MinGW 套件，请用 -QtRoot 指定' }
        $QtRoot = $kit.FullName
    }
    $qtBin = Join-Path $QtRoot 'mingw_64\bin'
    if (-not (Test-Path (Join-Path $qtBin 'Qt6Core.dll'))) { $qtBin = Join-Path $QtRoot 'bin' }
    if (-not (Test-Path (Join-Path $qtBin 'Qt6Core.dll'))) { throw "-QtRoot 指定的目录里没有 Qt6Core.dll：$QtRoot" }
    # MinGW 运行库（libgcc、libstdc++ 等）在 Qt 安装根目录的 Tools 下；从 Qt 的 bin 逐级向上查找。
    $mingwBin = ''
    $dir = Split-Path $qtBin -Parent
    while ($dir) {
        $tools = Join-Path $dir 'Tools'
        if (Test-Path $tools) {
            $found = Get-ChildItem -Path $tools -Directory -ErrorAction SilentlyContinue |
                Where-Object {
                    $_.Name -like 'mingw*_64' -and
                    (Test-Path (Join-Path $_.FullName 'bin\libgcc_s_seh-1.dll'))
                } |
                Sort-Object Name -Descending |
                Select-Object -First 1
            if ($found) { $mingwBin = Join-Path $found.FullName 'bin'; break }
        }
        $parent = Split-Path $dir -Parent
        if ($parent -eq $dir) { break }
        $dir = $parent
    }
    $env:PATH = "$qtBin;$mingwBin;" + $env:PATH
}

if ($buildSimulator) {
    $qmake = Join-Path $qtBin 'qmake.exe'
    if (-not $mingwBin) { throw '未找到 MinGW 编译工具，请安装对应的 Qt MinGW 工具链。' }
    $make = Join-Path $mingwBin 'mingw32-make.exe'
    if (-not (Test-Path $qmake)) { throw "未找到 qmake：$qmake" }
    if (-not $mingwBin -or -not (Test-Path $make)) { throw '未找到 MinGW 编译工具，请安装对应的 Qt MinGW 工具链。' }
    New-Item -ItemType Directory -Force -Path $buildDirectory | Out-Null
    Push-Location -LiteralPath $buildDirectory
    try {
        Write-Host '增量编译 BoardSimulator...'
        & $qmake (Join-Path $simulatorRoot 'BoardSimulator.pro') 'CONFIG+=release' 'CONFIG-=debug'
        if ($LASTEXITCODE -ne 0) { throw '模拟器 qmake 失败，未启动程序。' }
        & $make -j2
        if ($LASTEXITCODE -ne 0) { throw '模拟器编译失败，未启动程序。' }
    } finally {
        Pop-Location
    }
}
if (-not (Test-Path $executable)) { throw "未生成模拟器：$executable" }
$executable = (Resolve-Path $executable).Path

# ---- 组装参数并启动 --------------------------------------------------------
$simulatorArgs = @('--boards', $Boards)
if ($Port -gt 0) { $simulatorArgs += @('--port', "$Port") }
if ($HostAddress) { $simulatorArgs += @('--host', $HostAddress) }
$simulatorArgs += $SimulatorArguments

Write-Host "启动模拟器：$executable"
Write-Host "参数：$($simulatorArgs -join ' ')"
Start-Process -FilePath $executable -ArgumentList $simulatorArgs -WorkingDirectory $exeDirectory
