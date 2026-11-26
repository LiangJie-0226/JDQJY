param([string[]]$Suites = @('calibration','csvexport','statistics','core','spectrum','uistates','waveinteraction','resilience','touchlayout','acqengine','soak','identity','identityui'))
$ErrorActionPreference='Stop'
$qtCandidates=@($env:QTDIR,'C:\Qt\6.11.0\mingw_64','D:\Application\Qt\6.10.2\mingw_64') | Where-Object { $_ -and (Test-Path (Join-Path $_ 'bin\qmake.exe')) }
if(!$qtCandidates) { throw 'Qt qmake not found. Set QTDIR.' }
$qtRoot=@($qtCandidates)[0]
$compilerCandidates=@($env:MINGW,'C:\Qt\Tools\mingw1310_64','D:\Application\Qt\Tools\mingw1310_64') | Where-Object { $_ -and (Test-Path (Join-Path $_ 'bin\mingw32-make.exe')) }
if(!$compilerCandidates) { throw 'MinGW make not found. Set MINGW.' }
$env:PATH="$qtRoot\bin;$(@($compilerCandidates)[0])\bin;$env:PATH"
$env:QT_QPA_PLATFORM='offscreen'; $env:QT_QUICK_BACKEND='software'; $env:QT_PLUGIN_PATH="$qtRoot\plugins"
$report=Join-Path $PSScriptRoot ('artifacts\audit-'+(Get-Date -Format 'yyyyMMdd-HHmmss')+'-'+[guid]::NewGuid().ToString('N').Substring(0,8))
New-Item -ItemType Directory -Force $report | Out-Null
function Invoke-CheckedNative([string]$File,[string[]]$Arguments,[string]$Log) {
    $previousPreference=$ErrorActionPreference
    try {
        $ErrorActionPreference='Continue' # Native compiler warnings must not abort PowerShell 5 pipelines.
        & $File @Arguments *> $Log
        $code=$LASTEXITCODE
    } finally { $ErrorActionPreference=$previousPreference }
    if($code -ne 0) { throw "$File failed (exit $code); see $Log" }
}
$summary=@()
foreach($suite in $Suites) {
    $directory=Join-Path $PSScriptRoot $suite
    Write-Output "Checking $suite"
    try {
        $projects=if($suite -eq 'acqengine') { @('mock_dll','tst_acqengine') } else { @($suite) }
        foreach($project in $projects) {
            $projectDirectory=if($suite -eq 'acqengine') {Join-Path $directory $project} else {$directory}
            # A source-directory moc shadows the freshly generated release moc in quoted includes.
            foreach($generated in Get-ChildItem -LiteralPath $projectDirectory -Filter '*.moc' -File) {
                if((Get-Content -LiteralPath $generated.FullName -TotalCount 8) -join "`n" -notmatch 'Created by: The Qt Meta Object Compiler') {throw "Unexpected source moc: $($generated.FullName)"}
                Remove-Item -LiteralPath $generated.FullName
                $object=Join-Path $projectDirectory ("release/"+$generated.BaseName+'.o')
                if(Test-Path -LiteralPath $object) {Remove-Item -LiteralPath $object}
            }
            Push-Location $projectDirectory
            try {
                Invoke-CheckedNative 'qmake' @("$project.pro",'-o','Makefile.audit','CONFIG+=release','CONFIG-=debug','CONFIG-=debug_and_release','CONFIG+=c++17','DESTDIR=release','OBJECTS_DIR=release','MOC_DIR=release','RCC_DIR=release') (Join-Path $report "$suite-$project-qmake.log")
                Invoke-CheckedNative 'mingw32-make' @('-f','Makefile.audit','-j6') (Join-Path $report "$suite-$project-build.log")
            } finally {Pop-Location}
        }
        $executable=if($suite -eq 'acqengine') {'tst_acqengine\release\tst_acqengine.exe'} else {"release\tst_$suite.exe"}
        # Screenshots and relative diagnostics belong with this run, never in the checkout root.
        Push-Location $report
        try {
            Invoke-CheckedNative (Join-Path $directory $executable) @('-o',"$(Join-Path $report "$suite-results.txt"),txt") (Join-Path $report "$suite-console.log")
        } finally { Pop-Location }
        $results=Get-Content (Join-Path $report "$suite-results.txt") -Raw
        if($results -match 'FAIL!|QFATAL|[1-9][0-9]* failed') {throw 'test failures in result file'}
        if($results -notmatch 'Totals:.*0 failed') {throw 'test completion could not be verified'}
        $summary += [pscustomobject]@{suite=$suite;status='passed';detail=($results -split "`n" | Where-Object {$_ -match '^Totals:'}) -join ''}
    } catch {
        $summary += [pscustomobject]@{suite=$suite;status='failed';detail=$_.Exception.Message}
    }
    $summary | ConvertTo-Json | Set-Content -Encoding utf8 (Join-Path $report 'summary.json')
}
$summary | Format-Table -AutoSize
Write-Output "Evidence: $report"
if($summary.status -contains 'failed') {exit 1}
