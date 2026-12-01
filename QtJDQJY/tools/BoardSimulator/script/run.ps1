# ============================================================
# run.ps1 — 启动 BoardSimulator（下位机板卡模拟器）
#
# 只负责运行：不构建、不打包。请先用 Qt Creator 打开 BoardSimulator.pro 构建一次。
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
# 程序位置：不指定 -ExePath 时，在下列目录里找最新的 BoardSimulator.exe
#   tools\BoardSimulator\build\…     Qt Creator 的构建目录（release 构建在 release\，debug 在 debug\）
#   build\…                          命令行构建的输出位置
#
# 可选参数：
#   -ExePath            直接指定 BoardSimulator.exe
#   -QtRoot             Qt 版本目录（如 C:\Qt\6.12.1）。exe 旁边没有 Qt 运行库时，
#                       为本次启动把 Qt 和 MinGW 的 bin 加进 PATH；不指定时自动探测
#   -Boards  -Port  -Host  -SimulatorArguments   见上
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

# 本脚本位于 <工程>\tools\BoardSimulator\script，工程根目录上溯三级。
$projectRoot = Split-Path (Split-Path (Split-Path $PSScriptRoot -Parent) -Parent) -Parent

# ---- 找到模拟器程序 --------------------------------------------------------
$executable = $ExePath
if (-not $executable) {
    # 常见构建位置：Qt Creator 的构建目录（tools\BoardSimulator\build，由 .pro.user 中的 shadowDir 决定）
    # 和命令行构建的输出位置（build）。qmake 默认布局下 release 构建在 release\ 子目录、debug 在 debug\。
    $candidates = @()
    $searchFolders = @(
        (Join-Path $PSScriptRoot '..\build'),
        (Join-Path $projectRoot 'build'),
        (Join-Path $projectRoot 'tools\build')
    )
    foreach ($folder in $searchFolders) {
        if (Test-Path $folder) {
            $candidates += Get-ChildItem -Path $folder -Recurse -Filter 'BoardSimulator.exe' -File -ErrorAction SilentlyContinue
        }
    }
    $newest = $candidates | Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if (-not $newest) {
        throw '未找到 BoardSimulator.exe。请先用 Qt Creator 打开 BoardSimulator.pro 构建一次，或用 -ExePath 指定程序位置。'
    }
    $executable = $newest.FullName
}
if (-not (Test-Path $executable)) { throw "指定的模拟器程序不存在：$executable" }
$executable = (Resolve-Path $executable).Path
$exeDirectory = Split-Path $executable -Parent

# ---- 运行库搜索路径 --------------------------------------------------------
# exe 旁边没有 Qt 运行库时（Qt Creator 或构建脚本直接构建的情况），只对本次启动补上 PATH。
if (-not (Test-Path (Join-Path $exeDirectory 'Qt6Core.dll'))) {
    if (-not $QtRoot) {
        $kits = @()
        foreach ($base in @('D:\Application\Qt', 'C:\Qt')) {
            if (Test-Path $base) {
                $kits += Get-ChildItem -Path $base -Directory -ErrorAction SilentlyContinue |
                    Where-Object { Test-Path (Join-Path $_.FullName 'mingw_64\bin\qmake.exe') }
            }
        }
        $kit = $kits |
            Sort-Object { try { [version]$_.Name } catch { [version]'0.0' } } -Descending |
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

# ---- 组装参数并启动 --------------------------------------------------------
$simulatorArgs = @('--boards', $Boards)
if ($Port -gt 0) { $simulatorArgs += @('--port', "$Port") }
if ($HostAddress) { $simulatorArgs += @('--host', $HostAddress) }
$simulatorArgs += $SimulatorArguments

Write-Host "启动模拟器：$executable"
Write-Host "参数：$($simulatorArgs -join ' ')"
Start-Process -FilePath $executable -ArgumentList $simulatorArgs -WorkingDirectory $exeDirectory
