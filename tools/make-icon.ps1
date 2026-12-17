# Draws res\app.ico: a rounded square in the app's colors with a white clipboard, as PNG images from 16 to 256 px.
# Rerun after changing the design, then rebuild.
#   powershell -ExecutionPolicy Bypass -File tools\make-icon.ps1
# ASCII-only on purpose: PowerShell 5.1 reads a BOM-less .ps1 as the ANSI codepage.
Add-Type -AssemblyName System.Drawing
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$sizes = 16, 20, 24, 32, 40, 48, 64, 256
$pngs = New-Object 'System.Collections.Generic.List[byte[]]'

function P([single]$x, [single]$y) { New-Object System.Drawing.PointF ($x * $script:w), ($y * $script:w) }

foreach ($s in $sizes) {
    $bmp = New-Object System.Drawing.Bitmap $s, $s, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality

    # Rounded square filling the image, corner radius ~23%.
    $script:w = [single]$s
    $w = $script:w
    $r = $w * 0.23
    $d = 2 * $r
    $path = New-Object System.Drawing.Drawing2D.GraphicsPath
    $path.AddArc(0, 0, $d, $d, 180, 90)
    $path.AddArc($w - $d, 0, $d, $d, 270, 90)
    $path.AddArc($w - $d, $w - $d, $d, $d, 0, 90)
    $path.AddArc(0, $w - $d, $d, $d, 90, 90)
    $path.CloseFigure()
    $rect = New-Object System.Drawing.RectangleF 0, 0, $w, $w
    $top = [System.Drawing.ColorTranslator]::FromHtml('#2fa37a')
    $bottom = [System.Drawing.ColorTranslator]::FromHtml('#1d654c')
    $fill = New-Object System.Drawing.Drawing2D.LinearGradientBrush $rect, $top, $bottom, ([single]60)
    $g.FillPath($fill, $path)

    # A clipboard: a white board with its clip, two lines of text on it.
    $pen = New-Object System.Drawing.Pen ([System.Drawing.Color]::White), ([single]([math]::Max(1.2, $w * 0.075)))
    $pen.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round
    $bx = $w * 0.27; $by = $w * 0.25; $boardW = $w * 0.46; $boardH = $w * 0.55; $br = $w * 0.08
    $board = New-Object System.Drawing.Drawing2D.GraphicsPath
    $board.AddArc($bx, $by, 2 * $br, 2 * $br, 180, 90)
    $board.AddArc($bx + $boardW - 2 * $br, $by, 2 * $br, 2 * $br, 270, 90)
    $board.AddArc($bx + $boardW - 2 * $br, $by + $boardH - 2 * $br, 2 * $br, 2 * $br, 0, 90)
    $board.AddArc($bx, $by + $boardH - 2 * $br, 2 * $br, 2 * $br, 90, 90)
    $board.CloseFigure()
    $g.DrawPath($pen, $board)
    $g.FillRectangle([System.Drawing.Brushes]::White, $w * 0.38, $w * 0.18, $w * 0.24, $w * 0.13)
    if ($s -ge 24) {
        $line = New-Object System.Drawing.Pen ([System.Drawing.Color]::White), ([single]($w * 0.06))
        $line.StartCap = [System.Drawing.Drawing2D.LineCap]::Round; $line.EndCap = [System.Drawing.Drawing2D.LineCap]::Round
        $g.DrawLine($line, $w * 0.37, $w * 0.48, $w * 0.63, $w * 0.48)
        $g.DrawLine($line, $w * 0.37, $w * 0.62, $w * 0.55, $w * 0.62)
    }

    $g.Dispose()
    $ms = New-Object System.IO.MemoryStream
    $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
    $pngs.Add($ms.ToArray())
}

# ICO: header, one 16-byte entry per image, then the PNG data.
$out = New-Object System.IO.MemoryStream
$bw = New-Object System.IO.BinaryWriter $out
$bw.Write([uint16]0); $bw.Write([uint16]1); $bw.Write([uint16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $px = [byte]($sizes[$i] % 256)   # 256 is written as 0
    $bw.Write($px); $bw.Write($px); $bw.Write([byte]0); $bw.Write([byte]0)
    $bw.Write([uint16]1); $bw.Write([uint16]32)
    $bw.Write([uint32]$pngs[$i].Length); $bw.Write([uint32]$offset)
    $offset += $pngs[$i].Length
}
foreach ($p in $pngs) { $bw.Write($p) }
$bw.Flush()
New-Item -ItemType Directory -Force -Path (Join-Path $root "res") | Out-Null
$ico = Join-Path $root "res\app.ico"
[System.IO.File]::WriteAllBytes($ico, $out.ToArray())
Write-Host "Wrote $ico ($([math]::Round($out.Length / 1KB)) KB)"
