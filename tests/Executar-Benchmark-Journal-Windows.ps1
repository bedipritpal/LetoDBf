param([switch]$SkipBuild)

$ErrorActionPreference = 'Stop'
Start-Transcript -Path (Join-Path $env:TEMP 'leto-journal-bench-report.txt') -Force | Out-Null
$root = Split-Path $PSScriptRoot -Parent
$work = Join-Path $env:TEMP ('LetoJournalBench-' + [guid]::NewGuid().ToString('N'))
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
    & hbmk2 tests\benchmark_local_journal.prg letodb.hbc -comp=zig -mt -gtstd ("-o" + $client)
    if ($LASTEXITCODE -ne 0) { throw 'Benchmark build failed' }
    $ErrorActionPreference = 'Stop'
    Pop-Location
    Push-Location $work
    Remove-Item Env:LETO_LOCAL_INCREMENTAL -ErrorAction SilentlyContinue
    & $client seed
    if ($LASTEXITCODE -ne 0) { throw 'Seed failed' }
    $results = @{ snapshot = @(); incremental = @() }
    $value = 2
    foreach ($mode in @('snapshot','incremental','incremental','snapshot','snapshot','incremental')) {
        if ($mode -eq 'incremental') { $env:LETO_LOCAL_INCREMENTAL = '1' }
        else { Remove-Item Env:LETO_LOCAL_INCREMENTAL -ErrorAction SilentlyContinue }
        $out = Join-Path $work 'stdout.txt'
        $errFile = Join-Path $work 'stderr.txt'
        $process = Start-Process -FilePath $client -ArgumentList 'update',([string]$value) -WorkingDirectory $work -RedirectStandardOutput $out -RedirectStandardError $errFile -PassThru
        # Keep the process handle so Windows PowerShell 5.1 can read ExitCode.
        $null = $process.Handle
        $peak = 0L
        $deadline = [DateTime]::UtcNow.AddSeconds(60)
        while (!$process.HasExited) {
            $size = 0L
            foreach ($name in @('.letodb-tx-build','.letodb-tx-active')) {
                $dir = Join-Path $work $name
                if (Test-Path $dir) {
                    $dirSize = 0L
                    foreach ($item in @(Get-ChildItem $dir -File -ErrorAction SilentlyContinue)) { $dirSize += $item.Length }
                    # A rename between the two probes can expose the same files twice.
                    if ($dirSize -gt $size) { $size = $dirSize }
                }
            }
            if ($size -gt $peak) { $peak = $size }
            if ([DateTime]::UtcNow -gt $deadline) { $process.Kill(); throw 'Benchmark timed out' }
            Start-Sleep -Milliseconds 10
        }
        $process.WaitForExit()
        $outputText = Get-Content $out -Raw
        if ($process.ExitCode -ne 0 -or $outputText -notmatch 'SQL_MS (\d+)') { throw "Benchmark failed: $outputText" }
        $results[$mode] += [pscustomobject]@{ Ms = [long]$Matches[1]; Peak = $peak }
        $value++
    }
    Write-Host ('DBF bytes: ' + (Get-Item (Join-Path $work 'bench_items.dbf')).Length)
    foreach ($mode in @('snapshot','incremental')) {
        $times = @($results[$mode] | ForEach-Object { $_.Ms })
        $median = ($times | Sort-Object)[1]
        $peak = ($results[$mode] | Measure-Object Peak -Maximum).Maximum
        Write-Host "$mode SQL ms: $($times -join ', '); median: $median; observed peak journal bytes: $peak"
    }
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
