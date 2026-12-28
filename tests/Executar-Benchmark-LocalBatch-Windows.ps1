param([switch]$SkipBuild)
$ErrorActionPreference = 'Stop'
Start-Transcript -Path (Join-Path $env:TEMP 'leto-batch-benchmark.txt') -Force | Out-Null
$root = Split-Path $PSScriptRoot -Parent
$work = Join-Path $env:TEMP ('LetoBatchBench-' + [guid]::NewGuid().ToString('N'))
$oldOption = $env:LETO_LOCAL_INCREMENTAL
New-Item -ItemType Directory $work | Out-Null
Push-Location $root
try {
    $ErrorActionPreference = 'Continue'
    if (!$SkipBuild) {
        & hbmk2 rddleto.hbp -comp=zig -rebuild
        if ($LASTEXITCODE -ne 0) { throw 'RDD build failed' }
    }
    $client = Join-Path $work 'bench.exe'
    & hbmk2 tests\benchmark_local_batch.prg letodb.hbc -comp=zig -mt -gtstd ("-o" + $client)
    if ($LASTEXITCODE -ne 0) { throw 'Benchmark build failed' }
    $ErrorActionPreference = 'Stop'
    Remove-Item Env:LETO_LOCAL_INCREMENTAL -ErrorAction SilentlyContinue
    & $client seed
    if ($LASTEXITCODE -ne 0) { throw 'Seed failed' }
    $results = @{ snapshot = @(); incremental = @() }
    $value = 2
    foreach ($mode in @('snapshot','incremental','incremental','snapshot','snapshot','incremental')) {
        if ($mode -eq 'incremental') { $env:LETO_LOCAL_INCREMENTAL = '1' }
        else { Remove-Item Env:LETO_LOCAL_INCREMENTAL -ErrorAction SilentlyContinue }
        $outputText = & $client update ([string]$value) | Out-String
        if ($LASTEXITCODE -ne 0 -or $outputText -notmatch 'SQL_MS (\d+)') {
            throw "Benchmark failed: $outputText"
        }
        $results[$mode] += [long]$Matches[1]
        $value++
    }
    foreach ($mode in @('snapshot','incremental')) {
        $times = @($results[$mode])
        $median = ($times | Sort-Object)[1]
        Write-Host "$mode SQL ms: $($times -join ', '); median: $median"
    }
} catch {
    Write-Host ('ERROR: ' + $_.ToString())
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
