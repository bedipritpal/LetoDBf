param(
    [string]$OpenSSLRoot = 'C:\msys64\clang64',
    [string]$Resume = ''
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$work = Join-Path $env:TEMP ('LetoDBf-Join-' + [guid]::NewGuid().ToString('N'))
if ($Resume) {
    $work = [IO.Path]::GetFullPath($Resume)
    if ((Split-Path $work -Parent) -ne [IO.Path]::GetFullPath($env:TEMP).TrimEnd('\') -or
        (Split-Path $work -Leaf) -notmatch '^LetoDBf-Join-[0-9a-f]{32}$' -or
        !(Test-Path (Join-Path $work 'rddleto.hbp'))) { throw 'Retomada invalida' }
}
$report = Join-Path $PSScriptRoot 'SQLJoin-Windows-report.txt'
$ok = $false
function Write-Report([string]$message) {
    Add-Content -LiteralPath $report -Value $message -Encoding utf8
    Write-Host $message
}
try {
    Set-Content -LiteralPath $report -Value "JOIN recovery Windows $(Get-Date -Format o)" -Encoding utf8
    if (!$Resume) {
    New-Item -ItemType Directory -Path $work | Out-Null
    foreach ($dir in @('source','include','tests')) {
        New-Item -ItemType Directory -Path (Join-Path $work $dir) | Out-Null
    }
    foreach ($dir in @('source','include')) {
        Get-ChildItem -LiteralPath (Join-Path $root $dir) -Force |
            Copy-Item -Destination (Join-Path $work $dir) -Recurse -Force
    }
    foreach ($file in @('rddleto.hbp','letodb.hbp','letodb.hbc')) {
        Copy-Item -LiteralPath (Join-Path $root $file) -Destination $work
    }
    }
    foreach ($file in @('run_sql_join_crash.py','run_transaction_undo.py','test_sql_join_crash.prg')) {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot $file) -Destination (Join-Path $work 'tests')
    }
    $env:LETO_OPENSSL_ROOT = $OpenSSLRoot
    $env:PATH = (Join-Path $OpenSSLRoot 'bin') + ';' + $env:PATH
    Set-Location $work
    Write-Report "Compilando rddleto em $work"
    if (!$Resume) {
    $ErrorActionPreference = 'Continue'
    & hbmk2 rddleto.hbp -comp=zig -rebuild 2>&1 | Out-File (Join-Path $work 'build.log') -Encoding utf8
    $buildCode = $LASTEXITCODE
    $ErrorActionPreference = 'Stop'
    if ($buildCode -ne 0) { throw "Build rddleto falhou: $buildCode" }
    }
    $python = Get-Command python.exe -ErrorAction SilentlyContinue
    $py = Get-Command py.exe -ErrorAction SilentlyContinue
    $ErrorActionPreference = 'Continue'
    if ($py) {
        & $py.Source -3 tests/run_sql_join_crash.py 2>&1 | Out-File (Join-Path $work 'test.log') -Encoding utf8
    } elseif ($python) {
        & $python.Source tests/run_sql_join_crash.py 2>&1 | Out-File (Join-Path $work 'test.log') -Encoding utf8
    } else { throw 'Python 3 nao encontrado' }
    $code = $LASTEXITCODE
    $ErrorActionPreference = 'Stop'
    Write-Report ((Get-Content (Join-Path $work 'test.log') -Tail 60) -join [Environment]::NewLine)
    if ($code -ne 0) { throw "Teste falhou: $code" }
    Write-Report 'RESULTADO GERAL: OK'
    $ok = $true
} catch {
    Write-Report "FALHA: $_ ; arquivos em $work"
    exit 1
} finally {
    Set-Location $env:TEMP
    if ($ok) { Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue }
}
