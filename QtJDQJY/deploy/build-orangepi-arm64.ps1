# 作者 Liangjie，日期 2026-12-02
# 唯一 Windows 打包入口：Jammy ARM64 内源码编译 Qt 6.10.2，匹配现有香橙派系统。
[CmdletBinding()]
param(
    [ValidateRange(1,64)][int]$Jobs = 2,
    [string]$OutputDirectory,
    [switch]$BuildImageOnly,
    [switch]$RebuildImage,
    [string]$BaseImage = 'public.ecr.aws/docker/library/ubuntu:22.04'
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$projectRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$dockerExe = (Get-Command docker -ErrorAction Stop).Source
$imageName = 'relaytester-jammy-arm64-qt6-10-2'
if (!$OutputDirectory) { $OutputDirectory = Join-Path $projectRoot 'build\orangepi-arm64' }

function Invoke-Docker {
    # Windows PowerShell 会把 Docker 正常进度的 stderr 当作错误，退出码才是失败依据。
    $ErrorActionPreference = 'Continue'
    & $dockerExe @args
    if ($LASTEXITCODE -ne 0) { throw "Docker 执行失败（退出码 $LASTEXITCODE）：$($args -join ' ')" }
}

function Test-QtKeyboardImage {
    $ErrorActionPreference = 'Continue'
    $check = @'
set -e; qmake=/opt/qt-arm64/bin/qmake; plugins=$("$qmake" -query QT_INSTALL_PLUGINS); qml=$("$qmake" -query QT_INSTALL_QML); test -f "$plugins/platforminputcontexts/libqtvirtualkeyboardplugin.so" && test -f "$qml/QtQuick/VirtualKeyboard/qmldir"
'@
    & $dockerExe run --rm --pull never --platform linux/arm64 -e LANG=C.UTF-8 --entrypoint /bin/bash $imageName -c $check
    return ($LASTEXITCODE -eq 0)
}

Write-Host '香橙派 5 Plus：Ubuntu 22.04 Jammy / ARM64 / XFCE / Qt 6.10.2'
$dockerOs = Invoke-Docker info --format '{{.OSType}}'
if (($dockerOs -join '').Trim() -ne 'linux') { throw '请启动 Docker Desktop 并切换到 Linux 容器。' }
foreach ($entry in @('src', 'resource', 'db', 'data', 'config', 'tools', 'RelayTesterHost.pro')) {
    if (!(Test-Path -LiteralPath (Join-Path $projectRoot $entry))) { throw "项目缺少必需项：$entry" }
}

# 应用源码在打包时单独复制，普通打包可直接使用本机已有的 ARM64 Qt 镜像。
$imagePlatform = ''
if (!$RebuildImage -and !$PSBoundParameters.ContainsKey('BaseImage')) {
    $imagePlatform = & $dockerExe image ls --filter "reference=${imageName}:latest" --format '{{.ID}}'
    if ($LASTEXITCODE -ne 0) { throw '无法查询本机 Docker 镜像。' }
    if ($imagePlatform) {
        $imagePlatform = Invoke-Docker image inspect --format '{{.Os}}/{{.Architecture}}' $imageName
    }
}
if ($imagePlatform -eq 'linux/arm64' -and (Test-QtKeyboardImage)) {
    Write-Host "复用本机 Qt 编译镜像：$imageName"
} else {
    Write-Host '准备 Jammy ARM64 编译镜像；首次从源码编译 Qt，耗时较长。'
    $buildArguments = @('build', '--platform', 'linux/arm64', '--progress', 'plain',
        '--build-arg', "JOBS=$Jobs", '--build-arg', "BASE_IMAGE=$BaseImage",
        '-f', (Join-Path $PSScriptRoot 'Dockerfile.orangepi-arm64'), '-t', $imageName)
    if ($RebuildImage) { $buildArguments += '--no-cache' }
    $buildArguments += $PSScriptRoot
    Invoke-Docker @buildArguments
    if (!(Test-QtKeyboardImage)) { throw 'ARM64 编译镜像缺少 Qt 虚拟键盘插件或 QML 模块。' }
}
if ($BuildImageOnly) { Write-Host "编译镜像已就绪：$imageName"; return }

$null = New-Item -ItemType Directory -Path $OutputDirectory -Force
$outputRoot = (Resolve-Path -LiteralPath $OutputDirectory).Path
$runOutput = Join-Path $outputRoot ((Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + [guid]::NewGuid().ToString('N').Substring(0,8))
$null = New-Item -ItemType Directory -Path $runOutput
# XFCE 桌面使用 PNG 图标；在 Windows 打包侧转换，板端无需安装图像转换工具。
Add-Type -AssemblyName System.Drawing
$appIcon = [Drawing.Icon]::new((Join-Path $projectRoot 'resource\icons\app.ico'), 256, 256)
try {
    $iconBitmap = $appIcon.ToBitmap()
    try {
        $iconBitmap.Save((Join-Path $runOutput 'app.png'), [Drawing.Imaging.ImageFormat]::Png)
    } finally { $iconBitmap.Dispose() }
} finally { $appIcon.Dispose() }
$containerName = 'relaytester-jammy-build-' + [guid]::NewGuid().ToString('N').Substring(0,8)
$containerCreated = $false
$containerScript = @'
#!/bin/bash
set -euo pipefail
sed -i 's/\r$//' /work/project/tools/build-orangepi.sh
bash /work/project/tools/build-orangepi.sh /opt/qt-arm64
package_dir=$(find /work/project -maxdepth 1 -type d -name 'build-orangepi-*' -print -quit)
cp -a /opt/qt-arm64/source-licenses "$package_dir/RelayTesterHost/qt-licenses"
archive=$(find "$package_dir" -maxdepth 1 -type f -name '*.tar.gz' -print -quit)
tar -czf "$archive" -C "$package_dir" RelayTesterHost
(cd "$package_dir"; sha256sum "$(basename "$archive")" > "$archive.sha256")
cp "$archive" "$archive.sha256" "$package_dir/dependencies.log" /output/
'@
$scriptPath = Join-Path $runOutput 'build-in-container.sh'
[IO.File]::WriteAllText($scriptPath, $containerScript.Replace("`r`n", "`n"), [Text.UTF8Encoding]::new($false))
try {
    # 本机 Docker Desktop 的 Windows 目录挂载曾挂起，因此统一用 docker cp 传递文件。
    Invoke-Docker create --platform linux/arm64 --name $containerName $imageName sleep infinity
    $containerCreated = $true
    Invoke-Docker start $containerName
    Invoke-Docker exec $containerName mkdir -p /work/project /output
    foreach ($entry in @('src', 'resource', 'db', 'data', 'config', 'tools', 'RelayTesterHost.pro')) {
        Invoke-Docker cp (Join-Path $projectRoot $entry) "${containerName}:/work/project/"
    }
    Invoke-Docker cp (Join-Path $runOutput 'app.png') "${containerName}:/work/project/resource/icons/app.png"
    Invoke-Docker cp $scriptPath "${containerName}:/work/build-in-container.sh"
    Write-Host "开始编译与打包；输出目录：$runOutput"
    $previousEncoding = [Console]::OutputEncoding
    try {
        [Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
        Invoke-Docker exec -e "JOBS=$Jobs" -e LANG=C.UTF-8 -e LC_ALL=C.UTF-8 $containerName bash /work/build-in-container.sh
    } finally {
        [Console]::OutputEncoding = $previousEncoding
    }
    Invoke-Docker cp "${containerName}:/output/." $runOutput
    if (!(Get-ChildItem -LiteralPath $runOutput -Filter '*.tar.gz')) { throw '未生成安装包。' }
} finally {
    if ($containerCreated) { Invoke-Docker rm -f $containerName }
}
Write-Host "发布包：$runOutput"
Get-ChildItem -LiteralPath $runOutput -Filter '*.tar.gz' | Select-Object FullName,Length
Write-Host '在香橙派 XFCE 桌面终端解压后执行：bash RelayTesterHost/run.sh'
Write-Host '创建桌面图标：以桌面用户执行 bash RelayTesterHost/install-desktop.sh（不要加 sudo）。'
