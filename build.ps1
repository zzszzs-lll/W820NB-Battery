# Windows x64 / MSYS2 UCRT64. Run in PowerShell with g++ and windres on PATH,
# or pass the UCRT64 bin directory via -Toolchain.
param([string]$Toolchain)
$ErrorActionPreference = 'Stop'
$oldPath = $env:Path
if (!$env:SystemRoot) { $env:SystemRoot = 'C:\Windows' }
if (!$env:WINDIR) { $env:WINDIR = $env:SystemRoot }

function Invoke-Compiler([string]$Name, [string]$Options) {
    $info = New-Object System.Diagnostics.ProcessStartInfo
    $info.FileName = (Get-Command -CommandType Application $Name -ErrorAction Stop).Source
    $info.Arguments = $Options
    $info.UseShellExecute = $false
    $info.WorkingDirectory = $PSScriptRoot
    $process = [Diagnostics.Process]::Start($info)
    try {
        if (!$process.WaitForExit(60000)) {
            $process.Kill()
            throw "$Name timed out"
        }
        if ($process.ExitCode -ne 0) { throw "$Name failed ($($process.ExitCode))" }
    } finally {
        $process.Dispose()
    }
}

$resource = "app-$([guid]::NewGuid().ToString('N')).o"
try {
    if ($Toolchain) { $env:Path = "$Toolchain;$env:Path" }
    Invoke-Compiler 'windres.exe' "--codepage=65001 -i app.rc -o $resource"
    Invoke-Compiler 'g++.exe' ("-std=c++17 -Wall -Wextra -Os -s -ffunction-sections -fdata-sections " +
        "-fno-exceptions -fno-rtti -mwindows -municode -static -Wl,--gc-sections,--no-insert-timestamp " +
        "W820NB.cpp $resource -o W820NB.exe -lbthprops -lws2_32 -lshell32 -lgdi32 -luser32")
    Get-Item -LiteralPath (Join-Path $PSScriptRoot 'W820NB.exe')
} finally {
    $env:Path = $oldPath
    $tempObj = Join-Path $PSScriptRoot $resource
    if (Test-Path -LiteralPath $tempObj) { Remove-Item -LiteralPath $tempObj }
}
