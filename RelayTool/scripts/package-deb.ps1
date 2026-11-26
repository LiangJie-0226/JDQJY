param([string]$Version='1.0.0')
# Windows 侧打包入口：用 Docker Desktop（WSL2 后端）跑 arm64 容器，产出香橙派 .deb。
# 前置：安装 Docker Desktop for Windows（默认 WSL2 后端即可，arm64 由 qemu 模拟自动支持）。
# 用法：powershell -File scripts\package-deb.ps1 [-Version 1.0.1]
# 产物：build\installer\gsdsas-tool_<版本>_arm64.deb（首次构建约 10~20 分钟，依赖层缓存后仅编译）
# 注：PS5.1 下 *>/2>&1 重定都会把原生 stderr 警告升级为 NativeCommandError（同 build.ps1 07d28d4 教训），
#     因此所有 docker 调用经 cmd /c 中转，stderr 在 cmd 层丢弃，仅以退出码判定成败。
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent

function Invoke-Docker([string]$ArgLine) {
    cmd /c "docker $ArgLine 2>nul"
    if($LASTEXITCODE -ne 0){ throw "docker 失败（退出码 $LASTEXITCODE）：docker $ArgLine" }
}

if(-not (Get-Command docker -ErrorAction SilentlyContinue)){ throw '未找到 docker。请先安装 Docker Desktop for Windows。' }
Invoke-Docker 'info' | Out-Null

$tag='gsdsas-pack'
Write-Host "== arm64 容器构建（首次较慢，qemu 模拟）==" -ForegroundColor Cyan
Invoke-Docker "build -f scripts/docker/Dockerfile --platform linux/arm64 --build-arg VER=$Version -t $tag $root"

Write-Host "== 取出安装包 ==" -ForegroundColor Cyan
$outDir=Join-Path $root 'build/installer'
New-Item -ItemType Directory -Force $outDir | Out-Null
$id=(Invoke-Docker "create $tag").Trim()
try {
    Invoke-Docker "cp ${id}:/src/build/installer/. $outDir" | Out-Null
} finally { cmd /c "docker rm $id 2>nul" | Out-Null }

$deb=Join-Path $outDir "gsdsas-tool_${Version}_arm64.deb"
if(Test-Path -LiteralPath $deb){
    Write-Host ("完成：{0}（{1:N1} MB）" -f $deb,((Get-Item $deb).Length/1MB)) -ForegroundColor Green
    Write-Host "香橙派安装：拷过去后  sudo apt install ./gsdsas-tool_${Version}_arm64.deb"
} else { throw "未找到产物 $deb" }
