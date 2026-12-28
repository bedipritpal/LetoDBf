param([switch]$SkipBuild)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$work = Join-Path $env:TEMP ('LetoBatch-' + [guid]::NewGuid().ToString('N'))
$oldOption = $env:LETO_LOCAL_INCREMENTAL
New-Item -ItemType Directory $work | Out-Null
Push-Location $root
try {
    $ErrorActionPreference = 'Continue'
    if (!$SkipBuild) {
        & hbmk2 rddleto.hbp -comp=zig -rebuild
        if ($LASTEXITCODE -ne 0) { throw 'RDD build failed' }
    }
    $client = Join-Path $work 'client.exe'
    & hbmk2 tests\test_sql_local_batch.prg letodb.hbc -comp=zig -mt -gtstd ("-o" + $client)
    if ($LASTEXITCODE -ne 0) { throw 'Client build failed' }
    $ErrorActionPreference = 'Stop'
    foreach ($mode in @('snapshot','incremental')) {
        $dir = Join-Path $work $mode
        New-Item -ItemType Directory $dir | Out-Null
        $copy = Join-Path $dir 'client.exe'
        Copy-Item $client $copy
        if ($mode -eq 'incremental') { $env:LETO_LOCAL_INCREMENTAL = '1' }
        else { Remove-Item Env:LETO_LOCAL_INCREMENTAL -ErrorAction SilentlyContinue }
        foreach ($step in @('seed','commit','rollback','interrupt','recover')) {
            if ($step -eq 'recover') {
                Remove-Item Env:LETO_LOCAL_INCREMENTAL -ErrorAction SilentlyContinue
            }
            & $copy $step --disposable
            if ($LASTEXITCODE -ne 0) { throw "$mode $step failed" }
            if ($step -eq 'interrupt') {
                $active = Join-Path $dir '.letodb-tx-active'
                if (!(Test-Path $active)) { throw 'Journal missing' }
                if ($mode -eq 'incremental') {
                    $stream = [IO.File]::OpenRead($active)
                    try {
                        $magic = New-Object byte[] 9
                        if ($stream.Read($magic,0,9) -ne 9 -or
                            [Text.Encoding]::ASCII.GetString($magic) -ne 'LETOUNDO2') {
                            throw 'Incremental journal missing'
                        }
                    } finally { $stream.Dispose() }
                }
            }
        }
        if (Test-Path (Join-Path $dir '.letodb-tx-active')) { throw 'Journal not retired' }
    }
    Write-Host 'Managed local SQL batch: PASS'
} finally {
    $env:LETO_LOCAL_INCREMENTAL = $oldOption
    Pop-Location
    for ($i = 0; $i -lt 40; $i++) {
        try { Remove-Item $work -Recurse -Force; break }
        catch { if ($i -eq 39) { throw }; Start-Sleep -Milliseconds 500 }
    }
}
