# run-tests.ps1 — 构建并运行 QtJDQJY 自动化测试工程
#
# 用法：
#   .\tools\run-tests.ps1                  构建并运行下方清单中的全部测试
#   .\tools\run-tests.ps1 -Filter persist  只运行目标名包含 persist 的测试
#
# 可选参数：
#   -QtDir / -MingwDir  指定 Qt 套件与 MinGW 目录；不指定时在 D:\Application\Qt 与 C:\Qt 下
#                       自动探测最新的 Qt MinGW 套件及其配套的 mingw*_64 工具链。
param(
    [string]$QtDir,
    [string]$MingwDir,
    [string]$Filter = ""
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$projectRoot = Resolve-Path (Join-Path $PSScriptRoot "..")
$buildRoot = Join-Path $projectRoot "build\6.10.2"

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
Write-Host "Qt    : $QtDir"
Write-Host "MinGW : $MingwDir"

# 测试工程清单，新增测试工程时在这里登记一行：
#   Dir    tests 下的目录；Target 为工程 TARGET。
#   ExeDir exe 相对 build 根目录的子目录（多数与上位机同目录，留空即可）。
#   Stage  为 $true 时，运行前把案例XML和 BoardSimulator.exe 补到 ExeDir：
#          仅模拟器套件需要，因为它们按“exe 同级目录”查找这些文件。
$tests = @(
    @{ Dir = "acceptance";      Target = "acceptance_test";               ExeDir = "acceptance-qa";          Stage = $true },
    @{ Dir = "settings";        Target = "settings_validation_test";      ExeDir = "settings-validation-qa"; Stage = $false },
    @{ Dir = "persist";         Target = "persist_smoke_test";           ExeDir = "";                       Stage = $false },
    @{ Dir = "connection";      Target = "tcp_connection_test";          ExeDir = "";                       Stage = $false },
    @{ Dir = "codec";           Target = "bacp_codec_test";              ExeDir = "";                       Stage = $false },
    @{ Dir = "report_chain";    Target = "report_chain_test";            ExeDir = "";                       Stage = $false },
    @{ Dir = "shared_power";    Target = "shared_power_test";            ExeDir = "";                       Stage = $false },
    @{ Dir = "power_supply";    Target = "power_supply_simulation_test"; ExeDir = "power-simulation-qa";     Stage = $false },
    @{ Dir = "board_simulator"; Target = "board_simulator_test";         ExeDir = "";                       Stage = $false },
    @{ Dir = "board_simulator"; Target = "board_real_power_test";        ExeDir = "power-simulation-qa";     Stage = $true },
    @{ Dir = "ui";              Target = "workbench_report_ui_test";     ExeDir = "";                       Stage = $false },
    @{ Dir = "window_guard";    Target = "window_guard_test";            ExeDir = "window-guard-qa";        Stage = $false }
)
$selected = @($tests | Where-Object { $_.Target -like "*$Filter*" })
if ($selected.Count -eq 0) {
    Write-Host "没有与 -Filter `"$Filter`" 匹配的测试。可选："
    $tests | ForEach-Object { Write-Host "  $($_.Target)" }
    exit 0
}

function Invoke-Build($proFile, $buildDir, $qmakeArgs = @()) {
    New-Item -ItemType Directory -Force -Path $buildDir | Out-Null
    Push-Location $buildDir
    try {
        & "$QtDir\bin\qmake.exe" $proFile -spec win32-g++ "CONFIG+=release" @qmakeArgs
        if ($LASTEXITCODE -ne 0) { throw "qmake failed: $proFile" }
        & "$MingwDir\bin\mingw32-make.exe" -j8
        if ($LASTEXITCODE -ne 0) { throw "build failed: $proFile" }
    } finally {
        Pop-Location
    }
}

# 模拟器套件按“exe 同级目录”查找案例XML和 BoardSimulator.exe；其变体的 exe 不在 build 根目录，
# 运行前把这些文件补到该目录，保证变体与主测试的运行环境一致。
function Stage-RuntimeDir($dir) {
    $cases = Join-Path $dir "data\testcases"
    New-Item -ItemType Directory -Force -Path $cases | Out-Null
    Get-ChildItem -Path (Join-Path $projectRoot "data\testcases") -Filter *.xml |
        ForEach-Object { Copy-Item $_.FullName $cases -Force }
    $simulator = Join-Path $buildRoot "BoardSimulator.exe"
    if (Test-Path $simulator) {
        Copy-Item $simulator $dir -Force
    }
}

# 模拟器集成测试会启动 BoardSimulator.exe，先保证它已构建（与 build-board-simulator.ps1 共用中间产物）。
if (@($selected | Where-Object { $_.Dir -eq "board_simulator" }).Count -gt 0) {
    Invoke-Build (Join-Path $projectRoot "tools\BoardSimulator\BoardSimulator.pro") `
        (Join-Path $buildRoot "tools\BoardSimulator")
}

# 这些环境变量只应影响测试进程。脚本结束后恢复原值：在同一个 PowerShell 里接着启动上位机时，
# 不会继承离屏平台，也不会去读写测试用的临时配置文件。
$previousPlatform = $env:QT_QPA_PLATFORM
$previousPluginPath = $env:QT_QPA_PLATFORM_PLUGIN_PATH
$previousSettingsFile = $env:RELAY_SETTINGS_FILE

$env:QT_QPA_PLATFORM = "offscreen"
$env:QT_QPA_PLATFORM_PLUGIN_PATH = Join-Path $QtDir "plugins\platforms"
$failed = @()
try {
foreach ($test in $selected) {
    $proFile = Join-Path $projectRoot ("tests\{0}\{1}.pro" -f $test.Dir, $test.Target)
    if (-not (Test-Path $proFile)) {
        Write-Host "FAIL: 缺少工程文件 $proFile"
        $failed += $test.Target
        continue
    }
    $exeDir = if ($test.ExeDir) { Join-Path $buildRoot $test.ExeDir } else { $buildRoot }
    $qmakeArgs = @()
    if ($test.ExeDir) {
        New-Item -ItemType Directory -Force -Path $exeDir | Out-Null
        # 输出到独立目录的工程，在命令行上明确给出输出位置。工程文件里经 BUILD_ROOT 间接赋值、
        # 且不在构建目录上级链上的输出路径，qmake 会写成错误的相对路径，exe 落进多余的目录。
        $qmakeArgs = @("BUILD_ROOT=$exeDir", "-after", "DESTDIR=$exeDir")
    }
    Invoke-Build $proFile (Join-Path $buildRoot ("tests\{0}\{1}" -f $test.Dir, $test.Target)) $qmakeArgs
    if ($test.Stage) { Stage-RuntimeDir $exeDir }
    $exe = Join-Path $exeDir ("{0}.exe" -f $test.Target)
    if (-not (Test-Path $exe)) {
        Write-Host "FAIL: 缺少测试程序 $exe"
        $failed += $test.Target
        continue
    }
    # 每个测试工程使用全新的临时配置文件：与上位机同目录的测试程序不会再改写上位机自己的
    # config\settings.ini（例如把电源留在模拟模式）。Settings 通过 RELAY_SETTINGS_FILE 读取该路径。
    $settingsFile = Join-Path $env:TEMP ("jdqjy-tests\{0}.ini" -f $test.Target)
    New-Item -ItemType Directory -Force -Path (Split-Path $settingsFile) | Out-Null
    if (Test-Path $settingsFile) { Remove-Item $settingsFile -Force }
    $env:RELAY_SETTINGS_FILE = $settingsFile
    # 测试程序写到 stderr 的警告（例如 QTemporaryDir 清理失败）在调用方重定向输出时，会被 PowerShell
    # 当成终止性错误而中断整轮回归。执行测试期间按“继续”处理，是否失败只看退出码。
    $previousErrorAction = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    & $exe
    $testExitCode = $LASTEXITCODE
    $ErrorActionPreference = $previousErrorAction
    if ($testExitCode -ne 0) {
        Write-Host ("FAIL: {0}" -f $test.Target)
        $failed += $test.Target
    } else {
        Write-Host ("PASS: {0}" -f $test.Target)
    }
}
} finally {
    $env:QT_QPA_PLATFORM = $previousPlatform
    $env:QT_QPA_PLATFORM_PLUGIN_PATH = $previousPluginPath
    $env:RELAY_SETTINGS_FILE = $previousSettingsFile
}

if ($failed.Count -gt 0) {
    throw ("测试失败: {0}" -f ($failed -join ", "))
}
Write-Host ("PASS: {0} test projects" -f $selected.Count)
