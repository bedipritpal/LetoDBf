param([string]$Archive = (Join-Path $PSScriptRoot '.transaction-matrix.zip'))
$ErrorActionPreference = 'Stop'
$work = Join-Path $env:TEMP ('LetoDBf-TxMatrix-' + [guid]::NewGuid().ToString('N'))
$report = Join-Path $PSScriptRoot 'TransactionMatrix-Windows-report.txt'
$passed = $false
function Report([string]$message) {
    Add-Content -LiteralPath $report -Value $message -Encoding utf8
    Write-Host $message
}
try {
    Set-Content -LiteralPath $report -Value ("Windows transaction matrix " + (Get-Date -Format o)) -Encoding utf8
    New-Item -ItemType Directory -Path $work | Out-Null
    Expand-Archive -LiteralPath $Archive -DestinationPath $work
    Set-Location $work
    $env:LETO_OPENSSL_ROOT='C:\msys64\clang64'
    $env:PATH=($env:LETO_OPENSSL_ROOT + '\bin;') + $env:PATH
    $env:HB_COMPILER='zig'
    $ErrorActionPreference = 'Continue'
    & hbmk2 rddleto.hbp -comp=zig -rebuild 2>&1 | Out-File (Join-Path $work 'build.log') -Encoding utf8
    $code=$LASTEXITCODE
    $ErrorActionPreference = 'Stop'
    if ($code -ne 0) { throw 'Client build failed' }
    $python = (Get-Command python.exe -ErrorAction Stop).Source
    foreach ($flag in @('LETO_TEST_NTX','LETO_TEST_SMT','LETO_TEST_PT','LETO_TEST_CS','LETO_TEST_UTF8','LETO_TEST_UDF')) {
        Remove-Item ("Env:" + $flag) -ErrorAction SilentlyContinue
    }
    foreach ($mode in @('cdx-fpt','ntx-dbt','cdx-smt','ntx-smt')) {
        if ($mode -like 'ntx-*') { $env:LETO_TEST_NTX='1' } else { Remove-Item Env:LETO_TEST_NTX -ErrorAction SilentlyContinue }
        if ($mode -like '*-smt') { $env:LETO_TEST_SMT='1' } else { Remove-Item Env:LETO_TEST_SMT -ErrorAction SilentlyContinue }
        $out=Join-Path $work ($mode + '.out')
        $err=Join-Path $work ($mode + '.err')
        $p=Start-Process -FilePath $python -ArgumentList @('tests\run_transaction_crash_windows.py') -WorkingDirectory $work -PassThru -RedirectStandardOutput $out -RedirectStandardError $err
        $null=$p.Handle
        try { $p.PriorityClass='BelowNormal' } catch {}
        $hot=0
        $maxCpu=0
        $minFree=[double]::MaxValue
        $deadline=(Get-Date).AddSeconds(240)
        while (!$p.HasExited) {
            $cpu=[double](Get-CimInstance Win32_Processor | Measure-Object LoadPercentage -Average).Average
            $free=[double](Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory / 1024
            $maxCpu=[Math]::Max($maxCpu,$cpu)
            $minFree=[Math]::Min($minFree,$free)
            if ($cpu -ge 90) { $hot++ } else { $hot=0 }
            if ($hot -ge 3 -or $free -lt 1500 -or (Test-Path (Join-Path $PSScriptRoot '.burst-stop')) -or (Get-Date) -gt $deadline) {
                & taskkill.exe /PID $p.Id /T /F | Out-Null
                throw "Safety stop $mode"
            }
            Start-Sleep -Seconds 1
        }
        $p.WaitForExit()
        if ($p.ExitCode -ne 0) { throw "$mode failed. See $err and $out" }
        Report "$mode OK peak_CPU=$maxCpu% minimum_free_MB=$([Math]::Round($minFree))"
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
