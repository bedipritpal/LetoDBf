param([string]$Archive = (Join-Path $PSScriptRoot '.burst-compare.zip'))
$ErrorActionPreference = 'Stop'
$work = Join-Path $env:TEMP ('LetoDBf-Compare-' + [guid]::NewGuid().ToString('N'))
$report = Join-Path $PSScriptRoot 'ConnectionCompare-Windows-report.txt'
$openssl = 'C:\msys64\clang64'
$passed = $false
function Report([string]$message) {
    Add-Content -LiteralPath $report -Value $message -Encoding utf8
    Write-Host $message
}
function Build([string[]]$arguments, [string]$name) {
    $log = Join-Path $work ($name + '.log')
    Report "Build $name"
    $ErrorActionPreference = 'Continue'
    & hbmk2 @arguments 2>&1 | Out-File $log -Encoding utf8
    if ($LASTEXITCODE -ne 0) { throw "Build failed: $name" }
}
function Compare-Load([int]$programs, [int]$threads) {
    $tag = "$($programs)x$threads"
    $out = Join-Path $work ($tag + '.out')
    $err = Join-Path $work ($tag + '.err')
    $json = Join-Path $work ($tag + '.json')
    $arguments = @('after\tests\run_connection_burst.py',
        '--build','before','before\bin\letodb.exe','before\burst.exe',
        '--build','after','after\bin\letodb.exe','after\burst.exe',
        '--programs',"$programs",'--threads',"$threads",'--rounds','2','--repeats','3',
        '--timeout','120','--openssl',($openssl + '\bin\openssl.exe'),'--output',$json)
    $p = Start-Process -FilePath $script:python -ArgumentList $arguments -WorkingDirectory $work -PassThru -RedirectStandardOutput $out -RedirectStandardError $err
    $null = $p.Handle
    try { $p.PriorityClass = 'BelowNormal' } catch {}
    $hot = 0
    $maxCpu = 0
    $minFree = [double]::MaxValue
    $deadline = (Get-Date).AddSeconds(300)
    while (!$p.HasExited) {
        $cpu = [double](Get-CimInstance Win32_Processor | Measure-Object LoadPercentage -Average).Average
        $free = [double](Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory / 1024
        $maxCpu = [Math]::Max($maxCpu,$cpu)
        $minFree = [Math]::Min($minFree,$free)
        if ($cpu -ge 90) { $hot++ } else { $hot=0 }
        if ($hot -ge 3 -or $free -lt 1500 -or (Test-Path (Join-Path $PSScriptRoot '.burst-stop')) -or (Get-Date) -gt $deadline) {
            & taskkill.exe /PID $p.Id /T /F | Out-Null
            throw "Safety stop at $tag CPU=$cpu free_MB=$free"
        }
        Start-Sleep -Seconds 1
    }
    $p.WaitForExit()
    if ($p.ExitCode -ne 0) { throw "Load failed: $tag. See $err" }
    Copy-Item -LiteralPath $json -Destination (Join-Path $PSScriptRoot ("ConnectionCompare-Windows-" + $tag + '.json'))
    Report "$tag OK peak_CPU=$maxCpu% minimum_free_MB=$([Math]::Round($minFree))"
    return @{cpu=$maxCpu; free=$minFree}
}
try {
    Set-Content -LiteralPath $report -Value ("Windows TLS comparison " + (Get-Date -Format o)) -Encoding utf8
    New-Item -ItemType Directory -Path $work | Out-Null
    Expand-Archive -LiteralPath $Archive -DestinationPath $work
    $env:LETO_OPENSSL_ROOT=$openssl
    $env:PATH=($openssl + '\bin;') + $env:PATH
    $pythonCmd=Get-Command python.exe -ErrorAction SilentlyContinue
    if (!$pythonCmd) { throw 'Python executable not found' }
    $script:python=$pythonCmd.Source
    New-Item -ItemType Directory -Path (Join-Path $work 'before\tests') -Force | Out-Null
    Copy-Item (Join-Path $work 'after\tests\test_connection_burst.prg') (Join-Path $work 'before\tests')
    foreach ($revision in @('before','after')) {
        Set-Location (Join-Path $work $revision)
        Build @('rddleto.hbp','-comp=zig','-rebuild') "$revision-rddleto"
        Build @('letodb.hbp','-comp=zig','-rebuild') "$revision-letodb"
        Build @('tests\test_connection_burst.prg','letodb.hbc','-comp=zig','-mt','-gtstd','-oburst') "$revision-burst"
    }
    Set-Location $work
    foreach ($load in @(@(2,4),@(8,4),@(8,8),@(16,8),@(32,8))) {
        $metrics = Compare-Load $load[0] $load[1]
        if ($metrics.cpu -ge 75 -or $metrics.free -lt 2000) { throw 'Safety margin reached; higher loads skipped' }
    }
    Report 'RESULTADO GERAL: OK'
    $passed=$true
} catch {
    Report ("FALHA: " + $_.Exception.Message)
} finally {
    Set-Location $env:TEMP
    if ($passed) { Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue }
}
if (!$passed) { exit 1 }
