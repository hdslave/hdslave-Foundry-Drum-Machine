$ErrorActionPreference = "Stop"

$Root = Split-Path -Parent $MyInvocation.MyCommand.Path
$BuildDir = Join-Path $Root "build\windows"

cmake -S $Root -B $BuildDir -A x64 -T ClangCL
if ($LASTEXITCODE) { exit $LASTEXITCODE }
cmake --build $BuildDir --config Release --parallel
if ($LASTEXITCODE) { exit $LASTEXITCODE }

$TestExe = Join-Path $BuildDir "Release\host_test.exe"
$Clap = Join-Path $BuildDir "clap\Release\Foundry.clap"
if (-not (Test-Path $Clap)) {
    $Clap = Join-Path $BuildDir "clap\Foundry.clap"
}

& $TestExe $Clap
if ($LASTEXITCODE) { exit $LASTEXITCODE }
& (Join-Path $BuildDir "Release\audio_test.exe") $Clap
if ($LASTEXITCODE) { exit $LASTEXITCODE }
Write-Host "Built Foundry.clap! Copy it to: C:\Program Files\Common Files\CLAP\"
