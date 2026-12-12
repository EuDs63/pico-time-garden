# Build a compact single-channel atlas of the characters used by the controls.
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
$letters = '0123456789x '
$source = Get-Content "$PSScriptRoot/src/controls.cpp" -Raw -Encoding UTF8
foreach($c in $source.ToCharArray()){
    if ([int]$c -gt 127 -and !$letters.Contains($c)){$letters+=$c}
}
if($letters.Length -gt 256){throw "Atlas capacity exceeded"}
$dir="$PSScriptRoot/build"
$null = New-Item -ItemType Directory -Force $dir,"$PSScriptRoot/assets"
Set-Content -Path "$dir/letters.h" -Value ('constexpr wchar_t glyphs[]=L"'+$letters+'";') -Encoding utf8
$bmp=[Drawing.Bitmap]::new(1024,1024)
$g=[Drawing.Graphics]::FromImage($bmp)
$font=[Drawing.Font]::new('Microsoft YaHei',51,[Drawing.FontStyle]::Bold,[Drawing.GraphicsUnit]::Pixel)
$style=[Drawing.StringFormat]::new()
$style.Alignment=$style.LineAlignment=[Drawing.StringAlignment]::Center
$g.TextRenderingHint=[Drawing.Text.TextRenderingHint]::AntiAliasGridFit
$g.Clear([Drawing.Color]::Black)
try {
    for($i=0;$i -lt $letters.Length;++$i) {
        $x=32+64*($i%16)
        $y=32+64*[Math]::Floor($i/16)
        $g.DrawString([string]$letters[$i],$font,[Drawing.Brushes]::White,[Drawing.PointF]::new($x,$y),$style)
    }
    $box=[Drawing.Rectangle]::new(0,0,1024,1024)
    $bits=$bmp.LockBits($box,'ReadOnly','Format32bppArgb')
    $raw=[byte[]]::new(4194304)
    [Runtime.InteropServices.Marshal]::Copy($bits.Scan0,$raw,0,$raw.Length)
    $bmp.UnlockBits($bits)
    $atlas=[byte[]]::new(1048576)
    for($i=0;$i -lt $atlas.Length;++$i){$atlas[$i]=$raw[4*$i]}
    [IO.File]::WriteAllBytes("$PSScriptRoot/assets/glyphs.bin",$atlas)
} finally {
    $style.Dispose()
    $font.Dispose()
    $g.Dispose()
    $bmp.Dispose()
}
