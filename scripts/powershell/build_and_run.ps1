[CmdletBinding()]
param(
    [ValidateSet("tlm", "rtl")]
    [string]$Flavor = "tlm",

    [ValidateRange(0, 3)]
    [int]$Trace = 0,

    [ValidateSet("Release", "Debug")]
    [string]$Configuration = "Release"
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$BuildDir = Join-Path $RepoRoot "build"
$SetupScript = Join-Path $RepoRoot "tools\setup_windows.ps1"

if ($Flavor -eq "tlm" -and $Trace -gt 2) {
    throw "--trace level 3 requires -Flavor rtl"
}

if (Test-Path $SetupScript) {
    . $SetupScript
}

function Invoke-Checked {
    param([string]$Name, [scriptblock]$Command)

    Write-Host "`n== $Name ==" -ForegroundColor Cyan
    & $Command
    if ($LASTEXITCODE -ne 0) {
        throw "$Name failed with exit code $LASTEXITCODE"
    }
}

Invoke-Checked "Configure" {
    cmake -S $RepoRoot -B $BuildDir
}

Invoke-Checked "Build" {
    cmake --build $BuildDir --config $Configuration
}

Invoke-Checked "CTest suite" {
    ctest --test-dir $BuildDir -C $Configuration --output-on-failure
}

$Executable = Join-Path $BuildDir "$Configuration\riscv_tlm.exe"
if (-not (Test-Path $Executable)) {
    $Executable = Get-ChildItem $BuildDir -Filter riscv_tlm.exe -Recurse |
        Select-Object -First 1 -ExpandProperty FullName
}
if (-not $Executable) {
    throw "Could not find riscv_tlm.exe under $BuildDir"
}

$Python = (Get-Command python).Source
$Assembler = Join-Path $RepoRoot "tools\assembler.py"

$Samples = @(
    @{ Source = "tests\sum_1_to_100.s"; Hex = "build\sum_1_to_100.hex"; Expected = "5050" },
    @{ Source = "tests\all_opcodes.s"; Hex = "build\all_opcodes.hex"; Expected = "1" }
)

foreach ($Sample in $Samples) {
    $SourcePath = Join-Path $RepoRoot $Sample.Source
    $HexPath = Join-Path $RepoRoot $Sample.Hex
    Invoke-Checked "Assemble $($Sample.Source)" {
        & $Python $Assembler $SourcePath -o $HexPath
    }
    Invoke-Checked "Run $($Sample.Source) ($Flavor, trace=$Trace)" {
        & $Executable $HexPath --flavor $Flavor --trace $Trace --expect-x10 $Sample.Expected --coverage
    }
}

if (Test-Path (Join-Path $RepoRoot "tests\fibonacci.hex")) {
    Invoke-Checked "Run Fibonacci ($Flavor, trace=$Trace)" {
        & $Executable (Join-Path $RepoRoot "tests\fibonacci.hex") --flavor $Flavor --trace $Trace `
            --expect-x10 55 --coverage
    }
}
