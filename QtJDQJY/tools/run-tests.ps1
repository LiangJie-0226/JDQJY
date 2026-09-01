# run-tests.ps1 — 构建并运行 QtJDQJY 自动化测试工程
param(
    [string]$QtDir = "D:\Application\Qt\6.10.2\mingw_64",
    [string]$MingwDir = "D:\Application\Qt\Tools\mingw1310_64"
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$projectRoot = Resolve-Path (Join-Path $PSScriptRoot "..")
$buildRoot = Join-Path $projectRoot "build\6.10.2"
$env:PATH = "$QtDir\bin;$MingwDir\bin;" + $env:PATH

$tests = @(
    "persist\persist_smoke_test",
    "connection\tcp_connection_test",
    "codec\bacp_codec_test",
    "report_chain\report_chain_test",
    "ui\workbench_report_ui_test"
)
foreach ($test in $tests) {
    $sourcePro = Join-Path $projectRoot ("tests\" + $test + ".pro")
    $buildDir = Join-Path $buildRoot ("tests\" + (Split-Path $test -Parent))
    New-Item -ItemType Directory -Force -Path $buildDir | Out-Null
    Push-Location $buildDir
    try {
        & "$QtDir\bin\qmake.exe" $sourcePro -spec win32-g++ "CONFIG+=release"
        if ($LASTEXITCODE -ne 0) { throw "qmake 失败: $test" }
        & "$MingwDir\bin\mingw32-make.exe" -j8
        if ($LASTEXITCODE -ne 0) { throw "编译失败: $test" }
    } finally {
        Pop-Location
    }
}

$exes = @(
    "persist_smoke_test.exe",
    "tcp_connection_test.exe",
    "bacp_codec_test.exe",
    "report_chain_test.exe",
    "workbench_report_ui_test.exe"
)
$env:QT_QPA_PLATFORM = "offscreen"
$env:QT_QPA_PLATFORM_PLUGIN_PATH = Join-Path $QtDir "plugins\platforms"
foreach ($exe in $exes) {
    $path = Join-Path $buildRoot $exe
    if (-not (Test-Path $path)) { throw "缺少测试程序: $path" }
    & $path
    if ($LASTEXITCODE -ne 0) { throw "测试失败: $exe" }
}

Write-Host "PASS: persist / tcp / codec / report-chain / workbench-report-ui tests"
