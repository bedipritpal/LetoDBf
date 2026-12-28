# Prepare the archive from the repository root after committing:
# git archive --format=zip -o tests/.pr4-validation.zip HEAD source include '*.hbp' '*.hbc' tests/test_mt_mix.prg tests/test_mt_tables.prg tests/test_mt_connection.prg tests/test_mt_shared.prg tests/test_mt_detach.prg tests/test_mutex.prg tests/test_sql_aggregates.prg
# Run this script on Windows with Harbour, Zig and OpenSSL available.
param([string]$Archive = (Join-Path $PSScriptRoot '.pr4-validation.zip'), [string]$Resume = '')
$ErrorActionPreference = 'Stop'
$work = Join-Path $env:TEMP ('LetoDBf-PR4-' + [guid]::NewGuid().ToString('N'))
$report = Join-Path $PSScriptRoot 'PR4-Windows-report.txt'
$server = $null
$passed = $false
function Report([string]$message) {
    Add-Content -LiteralPath $report -Value $message -Encoding utf8
    Write-Host $message
}
function Build([string[]]$arguments, [string]$name) {
    $log = Join-Path $work ($name + '-build.log')
    Report "Build $name"
    $ErrorActionPreference = 'Continue'
    & hbmk2 @arguments 2>&1 | Out-File -FilePath $log -Encoding utf8
    if ($LASTEXITCODE -ne 0) { throw "Build $name failed. See $log" }
}
function Start-Server {
    if ($script:server -and !$script:server.HasExited) {
        $script:server.Kill()
        $script:server.WaitForExit()
    }
    $script:case++
    $dir = Join-Path $work ("case-" + $script:case)
    New-Item -ItemType Directory -Path (Join-Path $dir 'data') -Force | Out-Null
    @('[MAIN]','IP=127.0.0.1',"Port=$port",("DataPath=" + (Join-Path $dir 'data')),
      'Default_Driver=CDX','Share_Tables=0','No_Save_WA=1','Debug=0',
      'Pass_for_Login=0','EnableFileFunc=1','Allow_UDF=1') |
        Set-Content (Join-Path $work 'bin\letodb.ini') -Encoding ascii
    $options = @{
      FilePath=(Join-Path $work 'bin\letodb.exe'); ArgumentList=@('config','letodb.ini')
      WorkingDirectory=(Join-Path $work 'bin'); PassThru=$true
      RedirectStandardOutput=(Join-Path $dir 'server.out')
      RedirectStandardError=(Join-Path $dir 'server.err')
    }
    $script:server = Start-Process @options
    $null = $script:server.Handle
    for ($i=0; $i -lt 100; $i++) {
        if ($script:server.HasExited) { throw "Server exited $($script:server.ExitCode)" }
        $tcp = New-Object Net.Sockets.TcpClient
        try { $tcp.Connect('127.0.0.1',$port); return }
        catch { Start-Sleep -Milliseconds 100 }
        finally { $tcp.Dispose() }
    }
    throw 'Server startup timeout'
}
function Run-Case([string]$name, [string[]]$arguments, [bool]$shared) {
    Start-Server
    if ($shared) { $env:LETO_SHARED_POOL = '1' }
    else { Remove-Item Env:LETO_SHARED_POOL -ErrorAction SilentlyContinue }
    $env:LETO_TEST_ADDR = "//127.0.0.1:$port/"
    $tag = $name + $(if ($shared) {'-shared'} else {'-own'})
    $out = Join-Path $work ($tag + '.out')
    $err = Join-Path $work ($tag + '.err')
    $options = @{FilePath=(Join-Path $work ($name + '.exe')); WorkingDirectory=(Join-Path $work ("case-" + $script:case));
        RedirectStandardOutput=$out; RedirectStandardError=$err; PassThru=$true}
    if ($arguments.Count) { $options.ArgumentList = $arguments }
    $p = Start-Process @options
    $null = $p.Handle
    if (!$p.WaitForExit(120000)) { $p.Kill(); $p.WaitForExit(); throw "$tag timeout" }
    $p.WaitForExit()
    $outputText = [string](Get-Content $out -Raw -ErrorAction SilentlyContinue) +
                  [string](Get-Content $err -Raw -ErrorAction SilentlyContinue)
    if ($p.ExitCode -ne 0 -or $outputText -match 'bad threads:\s*[1-9]|alone against dbfcdx:\s*[1-9]|TOTAL ERRORS:\s*[1-9]|\bFAIL\b') {
        throw "$tag failed (exit $($p.ExitCode)). See $out"
    }
    Report "$tag OK"
}
try {
    Set-Content -LiteralPath $report -Value ("PR 4 Windows TLS " + (Get-Date -Format o)) -Encoding utf8
    if ($Resume) {
        $work = [IO.Path]::GetFullPath($Resume)
        if ((Split-Path $work -Parent) -ne [IO.Path]::GetFullPath($env:TEMP).TrimEnd('\') -or
            (Split-Path $work -Leaf) -notmatch '^LetoDBf-PR4-[0-9a-f]{32}$' -or
            !(Test-Path (Join-Path $work 'rddleto.hbp'))) { throw 'Invalid resume directory' }
    } else {
        New-Item -ItemType Directory -Path $work | Out-Null
        Expand-Archive -LiteralPath $Archive -DestinationPath $work
    }
    Set-Location $work
    $env:LETO_OPENSSL_ROOT = 'C:\msys64\clang64'
    $env:PATH = (Join-Path $env:LETO_OPENSSL_ROOT 'bin') + ';' + $env:PATH
    Remove-Item Env:LETO_TRANSPORT -ErrorAction SilentlyContinue
    if (!$Resume) {
        Build @('rddleto.hbp','-comp=zig','-rebuild') 'rddleto'
        Build @('letodbsvc.hbp','-comp=zig','-rebuild') 'letodbsvc'
        foreach ($test in @('test_mt_mix','test_mt_tables','test_mt_connection','test_mt_shared','test_mt_detach','test_mutex','test_sql_aggregates')) {
            Build @("tests\$test.prg",'letodb.hbc','-comp=zig','-mt','-gtstd',("-o" + (Join-Path $work $test))) $test
        }
    }
    # Both HBP files write bin/letodb. Build the interactive server last.
    Build @('letodb.hbp','-comp=zig','-rebuild') 'letodb'
    $cert = Join-Path $work 'ca.pem'
    $key = Join-Path $work 'key.pem'
    $conf = Join-Path $work 'openssl.cnf'
    @('[req]','distinguished_name=dn','prompt=no','[dn]','CN=localhost') | Set-Content $conf -Encoding ascii
    $env:OPENSSL_CONF = $conf
    $ErrorActionPreference = 'Continue'
    & (Join-Path $env:LETO_OPENSSL_ROOT 'bin\openssl.exe') req -x509 -newkey rsa:2048 -nodes -days 1 -keyout $key -out $cert -subj '/CN=localhost' -addext 'subjectAltName=IP:127.0.0.1' 2>&1 | Out-File (Join-Path $work 'openssl.log')
    $code = $LASTEXITCODE
    $ErrorActionPreference = 'Stop'
    if ($code -ne 0) { throw 'Certificate generation failed' }
    $env:LETO_TLS_CERT=$cert
    $env:LETO_TLS_KEY=$key
    $env:LETO_TLS_CA=$cert
    $port = 0
    for ($i=0; $i -lt 30 -and !$port; $i++) {
        $a = New-Object Net.Sockets.TcpListener([Net.IPAddress]::Loopback,0)
        $b = $null
        try {
            $a.Start()
            $candidate=$a.LocalEndpoint.Port
            if ($candidate -lt 65535) {
                $b=New-Object Net.Sockets.TcpListener([Net.IPAddress]::Loopback,($candidate+1))
                $b.Start()
                $port=$candidate
            }
        } catch {} finally { $a.Stop(); if ($b) { $b.Stop() } }
    }
    if (!$port) { throw 'Cannot reserve local ports' }
    $script:case=0
    $addr="127.0.0.1:$port"
    foreach ($shared in @($false,$true)) {
        Run-Case 'test_mt_mix' @($addr,'31','120','8') $shared
        Run-Case 'test_mt_tables' @($addr,'108','120','8') $shared
        Run-Case 'test_mt_connection' @($addr,'8','10') $shared
        Run-Case 'test_mt_shared' @() $shared
        Run-Case 'test_mt_detach' @($addr) $shared
        Run-Case 'test_mutex' @() $shared
    }
    Run-Case 'test_sql_aggregates' @("$port",'--disposable') $false
    Report 'RESULTADO GERAL: OK'
    $passed=$true
} catch {
    Report ("FALHA: " + $_.Exception.Message)
    Report ("Logs: " + $work)
} finally {
    if ($server -and !$server.HasExited) { $server.Kill(); $server.WaitForExit() }
    Set-Location $env:TEMP
    if ($passed) { Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue }
}
if (!$passed) { exit 1 }
