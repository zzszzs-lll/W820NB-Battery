# Render the supplied SVG paths once with librsvg (build.ps1 -RebuildArt).
# Battery: Bootstrap Icons (MIT). Headphones and digits: Phosphor Icons (MIT).
$ErrorActionPreference = 'Stop'
$source = Join-Path $PSScriptRoot '电池.svg'
[xml]$svg = [IO.File]::ReadAllText($source, [Text.Encoding]::UTF8)
function Get-ShapeXml([string]$Id) {
    $node = $svg.SelectSingleNode("//*[@id='$Id']")
    if (!$node) { throw "SVG shape missing: $Id" }
    $node.OuterXml
}

# 192 x 192 frame, followed by 3 x 4 cells of 64 x 64 pixels.
$cells = foreach ($i in 0..11) {
    $x = 32 + 64 * ($i % 3)
    $y = 224 + 64 * [Math]::Floor($i / 3)
    if ($i -eq 11) {
        "<rect x='$($x-11)' y='$($y-3)' width='22' height='6' rx='3'/>"
    } else {
        $id = if ($i -eq 10) { 'digits-100' } else { "digit-$i" }
        "<use xlink:href='#$id' transform='translate($x $y) scale(.2)' stroke='black' stroke-width='6' stroke-linejoin='round'/>"
    }
}
$art = @"
<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" width="192" height="448">
$($svg.svg.defs.OuterXml)
<svg width="192" height="192" viewBox="$($svg.svg.viewBox)">
$(Get-ShapeXml 'headphones')
$(Get-ShapeXml 'battery')
</svg>
$($cells -join [Environment]::NewLine)
</svg>
"@
$info = New-Object Diagnostics.ProcessStartInfo
$info.FileName = (Get-Command -CommandType Application 'rsvg-convert.exe').Source
$info.UseShellExecute = $false
$info.RedirectStandardInput = $true
$info.RedirectStandardOutput = $true
$proc = [Diagnostics.Process]::Start($info)
$png = [IO.MemoryStream]::new()
try {
    $copy = $proc.StandardOutput.BaseStream.CopyToAsync($png)
    $utf8 = [Text.Encoding]::UTF8.GetBytes($art)
    $proc.StandardInput.BaseStream.Write($utf8, 0, $utf8.Length)
    $proc.StandardInput.Close()
    if (!$proc.WaitForExit(15000)) { $proc.Kill(); throw 'SVG rendering timed out' }
    if ($proc.ExitCode -ne 0 -or !$copy.Wait(3000)) { throw 'SVG rendering failed' }
    $png.Position = 0
    Add-Type -AssemblyName System.Drawing
    $image = [Drawing.Bitmap]::new($png)
    try {
        if ($image.Width -ne 192 -or $image.Height -ne 448) { throw 'Invalid atlas size' }
        $bits = [byte[]]::new(448 * 24)
        for ($y=0; $y -lt 448; $y++) {
            for ($x=0; $x -lt 192; $x++) {
                if ($image.GetPixel($x,$y).A -ge 128) {
                    $i = $y*24 + ($x -shr 3)
                    $bits[$i] = $bits[$i] -bor (1 -shl ($x -band 7))
                }
            }
        }
        [IO.File]::WriteAllBytes((Join-Path $PSScriptRoot 'assets\tray-mask.bin'), $bits)
    } finally { $image.Dispose() }
} finally {
    $png.Dispose()
    $proc.Dispose()
}
