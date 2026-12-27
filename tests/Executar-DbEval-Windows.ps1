param(
    [string]$Archive = (Join-Path $PSScriptRoot '..\DbEval-Windows.zip'),
    [string]$OpenSSL = 'C:\msys64\clang64\bin\openssl.exe'
)
$ErrorActionPreference = 'Stop'
$work = Join-Path $env:TEMP ('LetoDBf-DbEval-' + [guid]::NewGuid().ToString('N'))
$report = Join-Path $PSScriptRoot 'DbEval-Windows-report.txt'
$server = $null
New-Item -ItemType Directory $work | Out-Null
function Write-Report([string]$Text) {
    Add-Content -LiteralPath $report -Value $Text -Encoding utf8
    Write-Host $Text
}
function Build-Project([string]$Name, [string[]]$Arguments) {
    Write-Report "Compilando $Name"
    $log = Join-Path $work ($Name + '-build.log')
    $ErrorActionPreference = 'Continue'
    & hbmk2 @Arguments 2>&1 | Out-File $log -Encoding utf8
    if ($LASTEXITCODE -ne 0) { throw "Falha em $Name. Log: $log" }
}
try {
    Set-Content $report "DbEval Windows - $(Get-Date -Format o)" -Encoding utf8
    Write-Report "Diretorio temporario: $work"
    Expand-Archive -LiteralPath $Archive -DestinationPath $work
    Set-Location $work
    if (!$env:LETO_OPENSSL_ROOT) {
        if ($env:HB_WITH_OPENSSL) {
            $env:LETO_OPENSSL_ROOT = Split-Path ($env:HB_WITH_OPENSSL.TrimEnd('\','/')) -Parent
        } else { $env:LETO_OPENSSL_ROOT = 'C:\msys64\clang64' }
    }
    $env:PATH = (Join-Path $env:LETO_OPENSSL_ROOT 'bin') + ';' + $env:PATH
    Build-Project 'rddleto' @('rddleto.hbp','-comp=zig','-rebuild')
    Build-Project 'letodb' @('letodb.hbp','-comp=zig','-rebuild')
    foreach ($name in @('test_dbeval_nested','test_mario_dbeval_for')) {
        Build-Project $name @((Join-Path $work "tests\$name.prg"),
            (Join-Path $work 'letodb.hbc'),'-comp=zig','-mt','-gtstd',
            ("-o" + (Join-Path $work $name)))
    }
    $cert = Join-Path $work 'ca.pem'
    $key = Join-Path $work 'key.pem'
    $conf = Join-Path $work 'openssl.cnf'
    @('[req]','distinguished_name=dn','prompt=no','[dn]','CN=localhost') |
        Set-Content $conf -Encoding ascii
    $env:OPENSSL_CONF = $conf
    & {
        $ErrorActionPreference = 'Continue'
        & $OpenSSL req -x509 -newkey rsa:2048 -nodes -days 1 -keyout $key -out $cert -subj '/CN=localhost' -addext 'subjectAltName=IP:127.0.0.1' 2>&1 |
            Out-File (Join-Path $work 'openssl.log') -Encoding utf8
        if ($LASTEXITCODE -ne 0) { throw 'Falha no certificado temporario' }
    }
    $env:LETO_TLS_CERT = $cert
    $env:LETO_TLS_KEY = $key
    $env:LETO_TLS_CA = $cert
    Remove-Item Env:LETO_TRANSPORT,Env:LETO_SHARED_POOL -ErrorAction SilentlyContinue
    $listener = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback,0)
    $listener.Start()
    $port = $listener.LocalEndpoint.Port
    $listener.Stop()
    if ($port -ge 65535) { throw 'Porta interna indisponivel' }
    $data = Join-Path $work 'data'
    New-Item -ItemType Directory $data | Out-Null
    @('[MAIN]','IP=127.0.0.1',"Port=$port","DataPath=$data",
      'Default_Driver=CDX','Share_Tables=0','No_Save_WA=1','Pass_for_Login=0') |
        Set-Content (Join-Path $work 'bin\letodb.ini') -Encoding ascii
    $server = Start-Process -FilePath (Join-Path $work 'bin\letodb.exe') -ArgumentList @('config','letodb.ini') -WorkingDirectory (Join-Path $work 'bin') -PassThru -RedirectStandardOutput (Join-Path $work 'server.out') -RedirectStandardError (Join-Path $work 'server.err')
    $ready = $false
    for ($i=0; $i -lt 100; $i++) {
        if ($server.HasExited) { break }
        $tcp = [Net.Sockets.TcpClient]::new()
        try { $tcp.Connect('127.0.0.1',$port); $ready = $true; break }
        catch { Start-Sleep -Milliseconds 100 }
        finally { $tcp.Dispose() }
    }
    if (!$ready) {
        foreach ($log in @('server.out','server.err','bin\letodbf.log')) {
            $path = Join-Path $work $log
            if (Test-Path $path) {
                Write-Report "$log :"
                Get-Content $path -Tail 30 | ForEach-Object { Write-Report $_ }
            }
        }
        throw "Servidor temporario nao iniciou. ExitCode=$($server.ExitCode)"
    }
    $endpoint = "//127.0.0.1:$port/"
    $env:LETO_REPRO_SERVER = $endpoint
    foreach ($case in @(
        @{Name='test_dbeval_nested'; Args=@('DBFCDX')},
        @{Name='test_dbeval_nested'; Args=@('LETO',$endpoint)},
        @{Name='test_mario_dbeval_for'; Args=@('for',(Join-Path $work 'for.log'))},
        @{Name='test_mario_dbeval_for'; Args=@('block',(Join-Path $work 'block.log'))}
    )) {
        $tag = $case.Name + '-' + $case.Args[0]
        $out = Join-Path $work ($tag + '.out')
        $err = Join-Path $work ($tag + '.err')
        $p = Start-Process -FilePath (Join-Path $work ($case.Name + '.exe')) -ArgumentList $case.Args -WorkingDirectory $work -PassThru -RedirectStandardOutput $out -RedirectStandardError $err
        $null = $p.Handle
        if (!$p.WaitForExit(90000)) { $p.Kill(); throw "$tag excedeu o tempo" }
        $p.WaitForExit()
        Write-Report "$tag exit=$($p.ExitCode)"
        Get-Content $out,$err -ErrorAction SilentlyContinue | ForEach-Object { Write-Report $_ }
        if ($p.ExitCode -ne 0) { throw "Falha em $tag" }
    }
    Write-Report 'RESULTADO GERAL: OK'
} catch {
    Write-Report "FALHA: $_"
    throw
} finally {
    if ($server -and !$server.HasExited) { $server.Kill(); $server.WaitForExit() }
    Write-Host "Relatorio: $report"
    Write-Host "Logs temporarios: $work"
}
