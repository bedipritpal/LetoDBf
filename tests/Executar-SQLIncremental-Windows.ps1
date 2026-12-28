param([switch]$SkipBuild)

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$work = Join-Path $env:TEMP ('LetoDelta-' + [guid]::NewGuid().ToString('N'))
$oldOption = $env:LETO_LOCAL_INCREMENTAL
$holder = $null
New-Item -ItemType Directory $work | Out-Null
Push-Location $root
try {
    $ErrorActionPreference = 'Continue'
    if (!$SkipBuild) {
        & hbmk2 rddleto.hbp -comp=zig -rebuild
        if ($LASTEXITCODE -ne 0) { throw 'RDD build failed' }
    }
    $client = Join-Path $work 'client.exe'
    & hbmk2 tests\test_sql_local_write.prg letodb.hbc -comp=zig -mt -gtstd ("-o" + $client)
    if ($LASTEXITCODE -ne 0) { throw 'Client build failed' }
    $ErrorActionPreference = 'Stop'
    $env:LETO_LOCAL_INCREMENTAL = '1'
    foreach ($step in @('seed','write','delta-interrupt')) {
        & $client $step --disposable
        if ($LASTEXITCODE -ne 0) { throw "$step failed" }
    }
    if (!(Test-Path (Join-Path $work '.letodb-tx-active'))) {
        throw 'Incremental journal was not published'
    }
    Remove-Item Env:LETO_LOCAL_INCREMENTAL -ErrorAction SilentlyContinue
    foreach ($step in @('recover','read')) {
        & $client $step --disposable
        if ($LASTEXITCODE -ne 0) { throw "$step failed" }
    }
    if (Test-Path (Join-Path $work '.letodb-tx-active')) { throw 'Journal not retired' }
    $holder = Start-Process -FilePath $client -ArgumentList 'readhold','--disposable' -PassThru
    $ready = Join-Path $work 'locked.ready'
    for ($i = 0; $i -lt 100 -and !(Test-Path $ready); $i++) {
        if ($holder.HasExited) { throw 'Read guard exited early' }
        Start-Sleep -Milliseconds 50
    }
    if (!(Test-Path $ready)) { throw 'Read guard did not acquire the directory gate' }
    $env:LETO_LOCAL_INCREMENTAL = '1'
    & $client conflict --disposable
    if ($LASTEXITCODE -ne 0) { throw 'Directory exclusion failed' }
    Write-Host 'Incremental SQL, crash recovery and directory exclusion passed.'
}
finally {
    if ($holder -and !$holder.HasExited) { $holder.Kill(); $holder.WaitForExit() }
    $env:LETO_LOCAL_INCREMENTAL = $oldOption
    Pop-Location
    for ($i = 0; $i -lt 40; $i++) {
        try { Remove-Item $work -Recurse -Force; break }
        catch { if ($i -eq 39) { throw }; Start-Sleep -Milliseconds 500 }
    }
}
