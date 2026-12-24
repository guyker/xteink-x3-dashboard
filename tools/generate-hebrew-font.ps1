param(
  [Parameter(Mandatory = $true)]
  [string]$FontPath
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$fonts = New-Object System.Drawing.Text.PrivateFontCollection
$fonts.AddFontFile((Resolve-Path -LiteralPath $FontPath).Path)
$font = New-Object System.Drawing.Font($fonts.Families[0], 22,
  [System.Drawing.FontStyle]::Regular, [System.Drawing.GraphicsUnit]::Pixel)
$output = New-Object System.Text.StringBuilder
[void]$output.AppendLine('#pragma once')
[void]$output.AppendLine('#include <stdint.h>')
[void]$output.AppendLine('// Noto Sans Hebrew bitmap subset; see fonts/NotoSansHebrew-OFL.txt.')
[void]$output.AppendLine('struct HebrewGlyph { uint16_t codepoint; uint16_t rows[22]; };')
[void]$output.AppendLine('static const HebrewGlyph HEBREW_GLYPHS[] = {')
foreach ($cp in 0x05D0..0x05EA) {
  $bitmap = New-Object System.Drawing.Bitmap(40, 40)
  $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
  $graphics.Clear([System.Drawing.Color]::White)
  $graphics.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::AntiAliasGridFit
  $graphics.DrawString([string][char]$cp, $font, [System.Drawing.Brushes]::Black,
    [single]4, [single]0, [System.Drawing.StringFormat]::GenericTypographic)
  $minX = 40
  $maxX = -1
  for ($y = 0; $y -lt 40; $y++) {
    for ($x = 0; $x -lt 40; $x++) {
      if ($bitmap.GetPixel($x, $y).R -lt 160) {
        if ($y -lt 6 -or $y -ge 28) { throw ('Glyph U+{0:X4} exceeds height' -f $cp) }
        $minX = [Math]::Min($minX, $x)
        $maxX = [Math]::Max($maxX, $x)
      }
    }
  }
  if ($maxX -lt $minX -or $maxX - $minX + 1 -gt 16) {
    throw ('Glyph U+{0:X4} exceeds width or is empty' -f $cp)
  }
  $offsetX = [int][Math]::Floor((16 - ($maxX - $minX + 1)) / 2)
  [void]$output.Append(('  {{ 0x{0:X4}, {{ ' -f $cp))
  for ($row = 0; $row -lt 22; $row++) {
    if ($row -gt 0) { [void]$output.Append(', ') }
    $bits = 0
    for ($x = $minX; $x -le $maxX; $x++) {
      if ($bitmap.GetPixel($x, $row + 6).R -lt 160) {
        $bits = $bits -bor (1 -shl (15 - ($offsetX + $x - $minX)))
      }
    }
    [void]$output.Append(('0x{0:X4}' -f $bits))
  }
  [void]$output.AppendLine(' } },')
  $graphics.Dispose()
  $bitmap.Dispose()
}
[void]$output.AppendLine('};')
$font.Dispose()
$fonts.Dispose()
$target = Join-Path $PSScriptRoot '..\src\hebrew_font.h'
[System.IO.File]::WriteAllText($target, $output.ToString(),
  (New-Object System.Text.UTF8Encoding($false)))
