# 作者 Liangjie，日期 2026-11-30
# 在 Windows 上执行。要求 Docker Desktop 使用 Linux 容器且支持 ARM64 仿真。
# 首次联网下载 Qt 并编译耗时较长。此脚本不安装 Docker 或修改系统配置。
[CmdletBinding()]
param([ValidateRange(1,64)][int]$Jobs=2, [string]$OutputDirectory, [switch]$RebuildImage, [string]$BaseImage='public.ecr.aws/docker/library/ubuntu:22.04')
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
$projectRoot=(Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$docker=(Get-Command docker -ErrorAction Stop).Source
if (!$OutputDirectory) { $OutputDirectory=Join-Path $projectRoot 'build\orangepi-release' }
$null=New-Item -ItemType Directory -Path $OutputDirectory -Force
$outputRoot=(Resolve-Path -LiteralPath $OutputDirectory).Path
$runOutput=Join-Path $outputRoot ((Get-Date -Format 'yyyyMMdd-HHmmss')+'-'+[guid]::NewGuid().ToString('N').Substring(0,8))
$null=New-Item -ItemType Directory -Path $runOutput
$imageName='relaytester-jammy-arm64-qt6-8-2'
& $docker info --format '{{.OSType}}'
if ($LASTEXITCODE -ne 0) { throw '请启动 Docker Desktop 的 Linux 容器环境。' }
# 先下载指定架构镜像，再单独检查仿真，避免将网络故障误报为架构问题。
$baseImageReady=$false
for ($attempt=1; $attempt -le 3; $attempt++) {
    Write-Host "下载 Ubuntu 22.04 ARM64 镜像（$attempt/3）..."
    & $docker pull --platform linux/arm64 $BaseImage
    if ($LASTEXITCODE -eq 0) { $baseImageReady=$true; break }
    if ($attempt -lt 3) { Start-Sleep -Seconds 5 }
}
if (!$baseImageReady) {
    throw '基础镜像下载失败。请检查 Docker Desktop 代理及所选镜像仓库的连接，或用 -BaseImage 指定可访问的 Ubuntu 22.04 ARM64 镜像；此时尚未检查 ARM64 仿真。'
}
# 禁止此步骤隐式下载，确保错误确实来自本地容器启动。
& $docker run --rm --pull=never --platform linux/arm64 $BaseImage uname -m
if ($LASTEXITCODE -ne 0) { throw 'Ubuntu ARM64 镜像已下载，但容器启动失败。请根据上方错误检查 ARM64 仿真或容器运行环境。' }
& $docker image inspect $imageName *> $null
$imageExists=$LASTEXITCODE -eq 0
if ($RebuildImage -or !$imageExists) {
    Write-Host '首次构建 Qt ARM64 镜像，下载及仿真编译可能耗时较长。'
    $buildArguments=@('build','--platform','linux/arm64','--progress','plain','--build-arg',"JOBS=$Jobs",'--build-arg',"BASE_IMAGE=$BaseImage",'-f',(Join-Path $PSScriptRoot 'Dockerfile.orangepi-arm64'),'-t',$imageName)
    if ($RebuildImage) { $buildArguments+='--no-cache' }
    $buildArguments+=$PSScriptRoot
    & $docker @buildArguments
    if ($LASTEXITCODE -ne 0) { throw 'Qt ARM64 镜像构建失败。' }
}
$containerScript=@'
set -euo pipefail
mkdir -p /work/project
for entry in src resource data config tools RelayTesterHost.pro; do
    cp -a "/src/$entry" /work/project/
done
sed -i 's/\r$//' /work/project/tools/build-orangepi.sh
bash /work/project/tools/build-orangepi.sh /opt/qt-arm64
package_dir=$(find /work/project -maxdepth 1 -type d -name 'build-orangepi-*' | head -1)
cp -a /opt/qt-arm64/source-licenses "$package_dir/RelayTesterHost/qt-licenses"
archive=$(find "$package_dir" -maxdepth 1 -type f -name '*.tar.gz' | head -1)
tar -czf "$archive" -C "$package_dir" RelayTesterHost
sha256sum "$archive" | sed "s|$package_dir/||" > "$archive.sha256"
cp "$archive" "$archive.sha256" "$package_dir/dependencies.log" /output/
'@
$scriptPath=Join-Path $runOutput 'build-in-container.sh'
[IO.File]::WriteAllText($scriptPath,$containerScript.Replace("`r`n","`n"),[Text.UTF8Encoding]::new($false))
$runArguments=@('run','--rm','--platform','linux/arm64',
    '--mount',"type=bind,source=$projectRoot,target=/src,readonly",
    '--mount',"type=bind,source=$runOutput,target=/output",
    '-e',"JOBS=$Jobs",$imageName,'bash','/output/build-in-container.sh')
& $docker @runArguments
if ($LASTEXITCODE -ne 0) { throw "打包失败，输出目录：$runOutput" }
Write-Host "发布包：$runOutput"
Get-ChildItem -LiteralPath $runOutput -Filter '*.tar.gz' | Select-Object FullName,Length
Write-Host '将 tar.gz 与 sha256 文件拷贝到 U 盘，在香橙派用户目录解压后运行 bash RelayTesterHost/run.sh。'
Write-Host '无需安装 Qt 开发环境；系统库、字体和串口权限仍需目标板确认。'
