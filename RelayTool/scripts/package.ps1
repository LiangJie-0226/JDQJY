param(
 [string]$Version='1.0.0',
 [string]$ISCC='',
 [string]$PayloadDirectory=''
)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
if($Version -notmatch '^\d+\.\d+\.\d+$'){throw 'Version must have major.minor.patch format'}
if(!$PayloadDirectory){
 $receipt=Join-Path $root 'build/publish/latest.json'
 if(!(Test-Path -LiteralPath $receipt)){throw 'Run scripts/build.ps1 before packaging.'}
 $PayloadDirectory=(Get-Content -LiteralPath $receipt -Raw | ConvertFrom-Json).payloadDirectory
}
$payload=(Resolve-Path -LiteralPath $PayloadDirectory).Path
foreach($file in @('RelayTool.exe','Qt6Core.dll','data/config.ini')){if(!(Test-Path -LiteralPath (Join-Path $payload $file))){throw "Incomplete build output: $file"}}
if(!$ISCC){
 $candidates=@((Join-Path $root 'build/installer-tools/inno/tools/ISCC.exe'),'C:\Program Files (x86)\Inno Setup 6\ISCC.exe')
 $ISCC=$candidates | Where-Object {Test-Path -LiteralPath $_} | Select-Object -First 1
}
if(!$ISCC){
 $tools=Join-Path $root 'build/installer-tools'
 New-Item -ItemType Directory -Force $tools | Out-Null
 $archive=Join-Path $tools 'inno.zip'
 Invoke-WebRequest -UseBasicParsing -Uri 'https://api.nuget.org/v3-flatcontainer/tools.innosetup/6.4.3/tools.innosetup.6.4.3.nupkg' -OutFile $archive
 Expand-Archive -LiteralPath $archive -DestinationPath (Join-Path $tools 'inno') -Force
 $ISCC=Join-Path $tools 'inno/tools/ISCC.exe'
 if((Get-AuthenticodeSignature -LiteralPath $ISCC).Status -ne 'Valid'){throw 'Compiler signature is invalid.'}
}
if(!(Test-Path -LiteralPath $ISCC)){throw 'Inno Setup compiler was not found.'}
$output=Join-Path $root 'build/installer'
New-Item -ItemType Directory -Force $output | Out-Null
$language=Join-Path $output 'ChineseSimplified.isl'
if(!(Test-Path -LiteralPath $language)){
 Invoke-WebRequest -UseBasicParsing -Uri 'https://raw.githubusercontent.com/jrsoftware/issrc/is-6_4_3/Files/Languages/Unofficial/ChineseSimplified.isl' -OutFile $language
}
$definition=@'
[Setup]
AppId=JDQJY.RelayTool.Desktop
AppName=RelayTool
AppVersion={#AppVersion}
DefaultDirName={localappdata}\Programs\RelayTool
DefaultGroupName=便携式无线采集装置
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
OutputDir={#OutputDir}
OutputBaseFilename=RelayTool-Setup-{#AppVersion}-x64
SetupIconFile={#ProjectRoot}\assets\app.ico
UninstallDisplayIcon={app}\RelayTool.exe
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
DisableProgramGroupPage=yes
[Languages]
Name: chinesesimp; MessagesFile: ChineseSimplified.isl
Name: english; MessagesFile: compiler:Default.isl
[Tasks]
Name: desktopicon; Description: "创建桌面快捷方式"; Flags: unchecked
[Files]
Source: "{#PayloadDir}\*"; DestDir: "{app}"; Excludes: "data\*"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#PayloadDir}\data\config.ini"; DestDir: "{app}\data"; Flags: onlyifdoesntexist uninsneveruninstall
[Icons]
Name: "{group}\RelayTool"; Filename: "{app}\RelayTool.exe"; WorkingDir: "{app}"
Name: "{group}\卸载"; Filename: "{uninstallexe}"
Name: "{autodesktop}\RelayTool"; Filename: "{app}\RelayTool.exe"; WorkingDir: "{app}"; Tasks: desktopicon
[Run]
Filename: "{app}\RelayTool.exe"; Description: "启动程序"; WorkingDir: "{app}"; Flags: nowait postinstall skipifsilent unchecked
'@
$setup=Join-Path $output 'setup.iss'
Set-Content -LiteralPath $setup -Value $definition -Encoding UTF8
& $ISCC "/DAppVersion=$Version" "/DPayloadDir=$payload" "/DOutputDir=$output" "/DProjectRoot=$root" $setup *> (Join-Path $output 'package.log')
if($LASTEXITCODE -ne 0){throw "Installer compilation failed. See $output/package.log"}
$installer=Join-Path $output "RelayTool-Setup-$Version-x64.exe"
Get-FileHash -LiteralPath $installer | Format-List
Write-Output "Installer: $installer"
