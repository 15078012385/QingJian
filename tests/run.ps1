$ErrorActionPreference = 'Stop'
$binary = Join-Path ([IO.Path]::GetTempPath()) ("qingjian-test-" + [guid]::NewGuid() + ".exe")
Push-Location $PSScriptRoot
try {
    g++ -std=c++20 -O2 -static timeline.cpp -o $binary
    if ($LASTEXITCODE) { throw 'Timeline test compilation failed' }
    & $binary
    if ($LASTEXITCODE) { throw 'Timeline regression test failed' }
    Write-Host 'PASS: timeline regression test'
} finally {
    Pop-Location
    if (Test-Path -LiteralPath $binary) { Remove-Item -LiteralPath $binary }
}
