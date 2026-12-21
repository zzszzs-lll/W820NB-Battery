# Windows x64 / MSYS2 UCRT64. Run in PowerShell with g++ and windres on PATH,
# or pass the UCRT64 bin directory via -Toolchain.
param([string]$Toolchain, [switch]$Test, [switch]$RebuildArt)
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
    $options = "-std=c++17 -Wall -Wextra -Os -s -ffunction-sections -fdata-sections " +
        "-fno-exceptions -fno-rtti -static -Wl,--gc-sections,--no-insert-timestamp"
    $libs = "-lbthprops -lws2_32 -lshell32 -lgdi32 -luser32 -ladvapi32 -luuid -lcfgmgr32 -lruntimeobject -lole32"
    if ($RebuildArt -or !(Test-Path -LiteralPath (Join-Path $PSScriptRoot 'assets\tray-mask.bin'))) {
        & (Join-Path $PSScriptRoot 'tray-art.ps1')
    }
    Invoke-Compiler 'windres.exe' "--codepage=65001 -i app.rc -o $resource"
    if ($Test) {
        $testExe = "$resource.exe"
        try {
            Invoke-Compiler 'g++.exe' "$options tests.cpp $resource -o $testExe $libs"
            Invoke-Compiler (Join-Path $PSScriptRoot $testExe) ""
        } finally {
            $testPath = Join-Path $PSScriptRoot $testExe
            if (Test-Path -LiteralPath $testPath) { Remove-Item -LiteralPath $testPath }
        }
        return
    }
    Invoke-Compiler 'g++.exe' "$options -mwindows -municode W820NB.cpp $resource -o W820NB.exe $libs"
    Get-Item -LiteralPath (Join-Path $PSScriptRoot 'W820NB.exe')
} finally {
    $env:Path = $oldPath
    $tempObj = Join-Path $PSScriptRoot $resource
    if (Test-Path -LiteralPath $tempObj) { Remove-Item -LiteralPath $tempObj }
}
