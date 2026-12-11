# Makes the Windows installer's wizard images (src/SV/Platform/Windows/Installer) from
# Icons/SpaceVisualiser Icon.png. Run it again after changing the icon.
#
#   ./Scripts/MakeInstallerImages.ps1
#
# Uses only .NET (System.Drawing), so it runs in Windows PowerShell 5.1 or PowerShell 7 on Windows.
# Writes, for each DPI scale Inno Setup picks from (100% to 250%):
#   WizardImage-<w>x<h>.png      the night sky panel on the left of the Welcome and Finished pages
#                                (aspect ratio 164:314, the sizes of Inno Setup's WizardImageFile)
#   WizardSmallImage-<n>.png     the icon at the top right of the other pages (WizardSmallImageFile)
# The stars are placed from a fixed seed, so the images are the same every time.

param(
    [string]$Icon = (Join-Path $PSScriptRoot '..\Icons\SpaceVisualiser Icon.png'),
    [string]$Destination = (Join-Path $PSScriptRoot '..\src\SV\Platform\Windows\Installer')
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

# Image areas at 100%, 125%, 150%, 175%, 200% and 250% (Inno Setup's WizardImageFile and
# WizardSmallImageFile topics)
$WizardSizes = @(@(202, 386), @(269, 515), @(336, 643), @(403, 772), @(430, 824), @(534, 1022))
$SmallSizes = @(58, 77, 97, 116, 124, 159)

$Icon = (Resolve-Path $Icon).Path
New-Item -ItemType Directory -Force $Destination | Out-Null
$Destination = (Resolve-Path $Destination).Path
Get-ChildItem $Destination -Filter 'Wizard*.png' | Remove-Item

function New-Color([string]$hex, [int]$alpha = 255) {
    $c = [System.Drawing.ColorTranslator]::FromHtml($hex)
    return [System.Drawing.Color]::FromArgb($alpha, $c.R, $c.G, $c.B)
}

function New-Canvas([int]$width, [int]$height) {
    $bitmap = New-Object System.Drawing.Bitmap($width, $height, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $graphics.CompositingQuality = [System.Drawing.Drawing2D.CompositingQuality]::HighQuality
    $graphics.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $graphics.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $graphics.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $graphics.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::AntiAliasGridFit
    return $bitmap, $graphics
}

# A soft round glow: colour at the centre fading to transparent at radius
function Add-Glow($graphics, [single]$x, [single]$y, [single]$radius, [System.Drawing.Color]$color) {
    $path = New-Object System.Drawing.Drawing2D.GraphicsPath
    $path.AddEllipse($x - $radius, $y - $radius, 2 * $radius, 2 * $radius)
    $brush = New-Object System.Drawing.Drawing2D.PathGradientBrush($path)
    $brush.CenterColor = $color
    $brush.SurroundColors = @([System.Drawing.Color]::FromArgb(0, $color.R, $color.G, $color.B))
    $graphics.FillPath($brush, $path)
    $brush.Dispose()
    $path.Dispose()
}

function Draw-Image($graphics, [System.Drawing.Image]$image, [single]$x, [single]$y, [single]$size) {
    $attributes = New-Object System.Drawing.Imaging.ImageAttributes
    $attributes.SetWrapMode([System.Drawing.Drawing2D.WrapMode]::TileFlipXY)
    $rect = [System.Drawing.Rectangle]::new([int]$x, [int]$y, [int]$size, [int]$size)
    $graphics.DrawImage($image, $rect, 0, 0, $image.Width, $image.Height, [System.Drawing.GraphicsUnit]::Pixel, $attributes)
    $attributes.Dispose()
}

function Draw-CentredText($graphics, [string]$text, [string]$fontName, [System.Drawing.FontStyle]$style,
                          [single]$size, [System.Drawing.Color]$color, [single]$width, [single]$y) {
    $font = New-Object System.Drawing.Font($fontName, $size, $style, [System.Drawing.GraphicsUnit]::Pixel)
    $brush = New-Object System.Drawing.SolidBrush($color)
    $format = New-Object System.Drawing.StringFormat
    $format.Alignment = [System.Drawing.StringAlignment]::Center
    $graphics.DrawString($text, $font, $brush, ([System.Drawing.RectangleF]::new(0, $y, $width, $size * 3)), $format)
    $format.Dispose()
    $brush.Dispose()
    $font.Dispose()
}

function Save-Png([System.Drawing.Bitmap]$bitmap, [string]$name) {
    $path = Join-Path $Destination $name
    $bitmap.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
    Write-Host "Wrote $path"
}

$iconImage = [System.Drawing.Image]::FromFile($Icon)
try {
    # ---- Wizard image: the icon on a night sky with faint orbits ----------------------------------
    foreach ($size in $WizardSizes) {
        $w = $size[0]; $h = $size[1]
        $s = $w / 202.0 # scale relative to 100%
        $bitmap, $graphics = New-Canvas $w $h
        try {
            # Deep blue sky, lighter at the top
            $sky = New-Object System.Drawing.Drawing2D.LinearGradientBrush(
                (New-Object System.Drawing.Point(0, 0)), (New-Object System.Drawing.Point(0, $h)),
                (New-Color '#1b3a7a'), (New-Color '#03060f'))
            $blend = New-Object System.Drawing.Drawing2D.ColorBlend(3)
            $blend.Colors = @((New-Color '#1b3a7a'), (New-Color '#0a1736'), (New-Color '#03060f'))
            $blend.Positions = @([single]0, [single]0.45, [single]1)
            $sky.InterpolationColors = $blend
            $graphics.FillRectangle($sky, 0, 0, $w, $h)
            $sky.Dispose()

            # Stars: the same pattern at every size
            $random = New-Object System.Random(1977)
            for ($i = 0; $i -lt 220; $i++) {
                $x = $random.NextDouble() * $w
                $y = $random.NextDouble() * $h
                $r = (0.35 + 1.1 * [Math]::Pow($random.NextDouble(), 3)) * $s
                $alpha = 70 + $random.Next(185)
                $tint = @('#ffffff', '#dfe8ff', '#fff3d6')[$random.Next(3)]
                $brush = New-Object System.Drawing.SolidBrush((New-Color $tint $alpha))
                $graphics.FillEllipse($brush, [single]($x - $r), [single]($y - $r), [single](2 * $r), [single](2 * $r))
                $brush.Dispose()
            }
            # A few bright stars with a cross-shaped sparkle
            foreach ($star in @(@(0.16, 0.08), @(0.86, 0.17), @(0.12, 0.66), @(0.88, 0.83), @(0.30, 0.93))) {
                $x = [single]($star[0] * $w); $y = [single]($star[1] * $h)
                Add-Glow $graphics $x $y ([single](5 * $s)) (New-Color '#ffffff' 120)
                $pen = New-Object System.Drawing.Pen((New-Color '#ffffff' 150), [single](0.8 * $s))
                $graphics.DrawLine($pen, $x - 6 * $s, $y, $x + 6 * $s, $y)
                $graphics.DrawLine($pen, $x, $y - 6 * $s, $x, $y + 6 * $s)
                $pen.Dispose()
            }

            # Orbits around the icon, tilted as in the icon
            $cx = [single]($w / 2); $cy = [single]($h * 0.36)
            $state = $graphics.Save()
            $graphics.TranslateTransform($cx, $cy)
            $graphics.RotateTransform(-14)
            for ($i = 0; $i -lt 5; $i++) {
                $rx = [single]((95 + 30 * $i) * $s); $ry = [single]($rx * 0.36)
                $pen = New-Object System.Drawing.Pen((New-Color '#9fb4e8' (46 - 6 * $i)), [single](0.9 * $s))
                if ($i % 2 -eq 1) { $pen.DashStyle = [System.Drawing.Drawing2D.DashStyle]::Dot }
                $graphics.DrawEllipse($pen, -$rx, -$ry, 2 * $rx, 2 * $ry)
                $pen.Dispose()
            }
            $graphics.Restore($state)

            # The Sun's warm glow behind the icon, then the icon
            Add-Glow $graphics $cx $cy ([single](105 * $s)) (New-Color '#ffb347' 44)
            $iconSize = [single](132 * $s)
            Draw-Image $graphics $iconImage ($cx - $iconSize / 2) ($cy - $iconSize / 2) $iconSize

            # Name and tag line
            Draw-CentredText $graphics 'Space' 'Segoe UI Semibold' ([System.Drawing.FontStyle]::Regular) ([single](27 * $s)) `
                (New-Color '#ffffff') $w ([single]($h * 0.565))
            Draw-CentredText $graphics 'Visualiser' 'Segoe UI Semibold' ([System.Drawing.FontStyle]::Regular) ([single](27 * $s)) `
                (New-Color '#ffffff') $w ([single]($h * 0.565 + 33 * $s))
            Draw-CentredText $graphics "The Solar System and beyond" 'Segoe UI' ([System.Drawing.FontStyle]::Regular) ([single](11.5 * $s)) `
                (New-Color '#ffc978') $w ([single]($h * 0.565 + 76 * $s))

            Save-Png $bitmap "WizardImage-${w}x${h}.png"
        }
        finally {
            $graphics.Dispose()
            $bitmap.Dispose()
        }
    }

    # ---- Small wizard image: the icon -------------------------------------------------------------
    foreach ($n in $SmallSizes) {
        $bitmap, $graphics = New-Canvas $n $n
        try {
            $graphics.CompositingMode = [System.Drawing.Drawing2D.CompositingMode]::SourceCopy
            Draw-Image $graphics $iconImage 0 0 $n
            Save-Png $bitmap "WizardSmallImage-$n.png"
        }
        finally {
            $graphics.Dispose()
            $bitmap.Dispose()
        }
    }
}
finally {
    $iconImage.Dispose()
}
