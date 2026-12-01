[CmdletBinding()]
param(
    [switch]$Install
)

$cmakeDir = "${env:ProgramFiles}\CMake\bin"
$llvmDir = "${env:ProgramFiles}\LLVM\bin"

if ($Install) {
    winget install --id Kitware.CMake --exact --accept-package-agreements --accept-source-agreements
    winget install --id LLVM.LLVM --exact --accept-package-agreements --accept-source-agreements
}

foreach ($directory in @($cmakeDir, $llvmDir)) {
    if (Test-Path $directory) {
        if (($env:Path -split ';') -notcontains $directory) {
            $env:Path = "$directory;$env:Path"
        }

        $userPath = [Environment]::GetEnvironmentVariable("Path", "User")
        $entries = @($userPath -split ';' | Where-Object { $_ })
        if ($entries -notcontains $directory) {
            [Environment]::SetEnvironmentVariable(
                "Path",
                (($entries + $directory) -join ';'),
                "User"
            )
        }
    }
}

Write-Host "CMake tools:"
Get-Command cmake, ctest -ErrorAction SilentlyContinue |
    Select-Object -Property Name, Source |
    Format-Table -AutoSize
