param(
 [string]$QtRoot='C:\Qt\6.11.0\mingw_64',
 [string]$MinGWRoot='C:\Qt\Tools\mingw1310_64',
 [switch]$DeployConfigOnly,
 [string]$OutputDirectory='',
 [string]$TemplateDirectory=''
)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
function Deploy-Configuration([string]$Destination,[string]$Templates) {
 $targetDirectory=Join-Path $Destination 'data'
 New-Item -ItemType Directory -Path $targetDirectory -Force | Out-Null
 foreach($name in @('config.ini','calibration.ini','alarm.ini')){
  $target=Join-Path $targetDirectory $name
  if(Test-Path -LiteralPath $target){continue}
  $legacy=Join-Path $Destination $name
  $template=Join-Path $Templates $name
  if(Test-Path -LiteralPath $legacy){Copy-Item -LiteralPath $legacy -Destination $target}
  elseif(Test-Path -LiteralPath $template){Copy-Item -LiteralPath $template -Destination $target}
 }
}
if($DeployConfigOnly){
 if(!$OutputDirectory){throw 'OutputDirectory is required for configuration deployment.'}
 if(!$TemplateDirectory){$TemplateDirectory=Join-Path $root 'data'}
 Deploy-Configuration $OutputDirectory $TemplateDirectory
 return
}

$env:PATH="$QtRoot\bin;$MinGWRoot\bin;$env:PATH"
foreach($tool in @("$QtRoot/bin/qmake.exe","$QtRoot/bin/windeployqt.exe","$MinGWRoot/bin/mingw32-make.exe")){if(!(Test-Path -LiteralPath $tool)){throw "Build tool not found: $tool"}}
$id=Get-Date -Format 'yyyyMMdd-HHmmss-ffff'
$work=Join-Path $root "build/release-build/$id"
$payload=Join-Path $root "build/publish/$id"
New-Item -ItemType Directory -Force $work,$payload | Out-Null
Push-Location $work
try {
 & "$QtRoot/bin/qmake.exe" (Join-Path $root 'RelayTool.pro') -o Makefile 'CONFIG+=release' 'CONFIG-=debug' -after 'TARGET=RelayTool'
 if($LASTEXITCODE -ne 0){throw 'qmake failed'}
 $prefBackup=$ErrorActionPreference
 $ErrorActionPreference='Continue' # 编译器stderr警告经PS管道成为NativeCommandError记录，Continue防误中断
 & "$MinGWRoot/bin/mingw32-make.exe" -j6 2>&1 | Out-File -FilePath (Join-Path $work 'build.log') -Encoding utf8
 $ErrorActionPreference=$prefBackup
 # 经cmd重定向避免PowerShell把编译器stderr警告升级为NativeCommandError而中断
 if($LASTEXITCODE -ne 0){throw "Build failed. See $work/build.log"}
} finally {Pop-Location}
$executable=Join-Path $root 'build/Desktop_Qt_6_10_2_MinGW_64_bit-Debug/bin/RelayTool.exe'
Copy-Item -LiteralPath $executable -Destination $payload
Copy-Item -LiteralPath (Join-Path $root 'Lib/JY5320/bin/JY5320Core.dll') -Destination $payload
Deploy-Configuration $payload (Join-Path $root 'data')
 $prefBackup=$ErrorActionPreference
 $ErrorActionPreference='Continue' # windeployqt的stderr提示同样防误中断
& "$QtRoot/bin/windeployqt.exe" --release --no-translations --compiler-runtime --qmldir (Join-Path $root 'qml') (Join-Path $payload 'RelayTool.exe') 2>&1 | Out-File -FilePath (Join-Path $work 'deploy.log') -Encoding utf8
 $ErrorActionPreference=$prefBackup
if($LASTEXITCODE -ne 0){throw "Runtime deployment failed. See $work/deploy.log"}
@{payloadDirectory=$payload;builtAt=(Get-Date).ToString('o')} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $root 'build/publish/latest.json') -Encoding UTF8
Write-Output "Ready to run: $payload/RelayTool.exe"
