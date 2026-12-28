param([string]$Archive = (Join-Path $PSScriptRoot '.transaction-matrix.zip'))
$ErrorActionPreference = 'Stop'
$work = Join-Path $env:TEMP ('LetoDBf-Access-' + [guid]::NewGuid().ToString('N'))
$report = Join-Path $PSScriptRoot 'TransactionAccess-Windows-report.txt'
$passed = $false
try {
    Set-Content -LiteralPath $report -Value ("Windows access validation " + (Get-Date -Format o)) -Encoding utf8
    New-Item -ItemType Directory -Path $work | Out-Null
    Expand-Archive -LiteralPath $Archive -DestinationPath $work
    $env:LETO_OPENSSL_ROOT='C:\msys64\clang64'
    $env:PATH=($env:LETO_OPENSSL_ROOT + '\bin;') + $env:PATH
    $env:HB_COMPILER='zig'
    $python=(Get-Command python.exe -ErrorAction Stop).Source
    $command=Join-Path $work 'run_access.py'
    @'
import subprocess, sys
subprocess.run(["hbmk2", "letodb.hbp", "-comp=zig", "-rebuild"], check=True)
subprocess.run([sys.executable, "tests/run_transaction_access_modes_windows.py"], check=True)
'@ | Set-Content -LiteralPath $command -Encoding ascii
    $out=Join-Path $work 'out.log'
    $err=Join-Path $work 'err.log'
    $p=Start-Process -FilePath $python -ArgumentList 'run_access.py' -WorkingDirectory $work -PassThru -RedirectStandardOutput $out -RedirectStandardError $err
    $null=$p.Handle
    try { $p.PriorityClass='BelowNormal' } catch {}
    $hot=0
    $peak=0
    $minFree=[double]::MaxValue
    $deadline=(Get-Date).AddSeconds(240)
    while (!$p.HasExited) {
        $cpu=[double](Get-CimInstance Win32_Processor | Measure-Object LoadPercentage -Average).Average
        $free=[double](Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory / 1024
        $peak=[Math]::Max($peak,$cpu)
        $minFree=[Math]::Min($minFree,$free)
        if ($cpu -ge 90) { $hot++ } else { $hot=0 }
        if ($hot -ge 3 -or $free -lt 1500 -or (Test-Path (Join-Path $PSScriptRoot '.burst-stop')) -or (Get-Date) -gt $deadline) {
            & taskkill.exe /PID $p.Id /T /F | Out-Null
            throw 'Safety limit reached'
        }
        Start-Sleep -Seconds 1
    }
    $p.WaitForExit()
    if ($p.ExitCode -ne 0) { throw "Test failed; logs in $work" }
    Add-Content -LiteralPath $report -Value ("7 scenarios passed; peak CPU=$peak%; minimum free MB=$([Math]::Round($minFree))") -Encoding utf8
    $passed=$true
} catch {
    Add-Content -LiteralPath $report -Value ("FAILED: " + $_.Exception.Message) -Encoding utf8
} finally {
    Set-Location $env:TEMP
    if ($passed) { Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue }
}
if (!$passed) { exit 1 }
