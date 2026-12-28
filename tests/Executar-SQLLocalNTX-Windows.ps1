param([switch]$SkipBuild)
$ErrorActionPreference = 'Stop'
Start-Transcript -Path (Join-Path $env:TEMP 'leto-ntx-report.txt') -Force | Out-Null
$root = Split-Path $PSScriptRoot -Parent
$work = Join-Path $env:TEMP ('LetoNTX-' + [guid]::NewGuid().ToString('N'))
$oldOption = $env:LETO_LOCAL_INCREMENTAL
New-Item -ItemType Directory $work | Out-Null
Push-Location $root
try {
    $ErrorActionPreference = 'Continue'
    if (!$SkipBuild) {
        & hbmk2 rddleto.hbp -comp=zig -rebuild
        if ($LASTEXITCODE -ne 0) { throw 'RDD build failed' }
    }
    $exe = Join-Path $work 'client.exe'
    & hbmk2 tests\test_sql_local_ntx.prg letodb.hbc -comp=zig -mt -gtstd ("-o" + $exe)
    if ($LASTEXITCODE -ne 0) { throw 'Client build failed' }
    $ErrorActionPreference = 'Stop'
    foreach ($mode in @('snapshot','incremental')) {
        $dir = Join-Path $work $mode
        New-Item -ItemType Directory $dir | Out-Null
        $client = Join-Path $dir 'client.exe'
        Copy-Item $exe $client
        if ($mode -eq 'incremental') { $env:LETO_LOCAL_INCREMENTAL = '1' }
        else { Remove-Item Env:LETO_LOCAL_INCREMENTAL -ErrorAction SilentlyContinue }
        foreach ($step in @('seed','write','interrupt','recover')) {
            & $client $step --disposable
            if ($LASTEXITCODE -ne 0) { throw "$mode $step failed" }
            if ($mode -eq 'incremental' -and $step -eq 'interrupt') {
                $journal = [IO.File]::OpenRead((Join-Path $dir '.letodb-tx-active'))
                try {
                    $magic = New-Object byte[] 9
                    if ($journal.Read($magic, 0, 9) -ne 9 -or
                        [Text.Encoding]::ASCII.GetString($magic) -ne 'LETOUNDO2') {
                        throw 'Incremental journal not published'
                    }
                } finally { $journal.Dispose() }
            }
        }
    }
    Write-Host 'DBFNTX managed SQL: PASS'
} catch {
    Write-Host ('ERROR: ' + $_.ToString())
    Write-Host $_.ScriptStackTrace
    throw
} finally {
    $env:LETO_LOCAL_INCREMENTAL = $oldOption
    Pop-Location
    for ($i = 0; $i -lt 40; $i++) {
        try { Remove-Item $work -Recurse -Force; break }
        catch { if ($i -eq 39) { throw }; Start-Sleep -Milliseconds 500 }
    }
    Stop-Transcript | Out-Null
}
