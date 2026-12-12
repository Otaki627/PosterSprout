# Share of dull texels (white, grey, black, pastel, very dark) in each mesh's baked BaseColor texture.
# Bake padding is exact black (0,0,0) and is skipped.
param([string]$List, [string]$Out)
Add-Type -AssemblyName System.Drawing
$roots = Get-ChildItem "$env:USERPROFILE\Desktop\Blender" -Directory -Filter "UE_Export_*" | ForEach-Object { $_.FullName }
$res = [ordered]@{}
foreach ($n in (Get-Content $List)) {
  $t = "T_" + $n.Substring(3) + "_BaseColor.png"
  $f = $null
  foreach ($r in $roots) { $p = Join-Path $r "Textures\$t"; if (Test-Path $p) { $f = $p; break } }
  if (-not $f) { Write-Output "missing $n"; continue }
  $bmp = [System.Drawing.Bitmap]::FromFile($f)
  $step = [Math]::Max(1, [int]($bmp.Width / 128))
  $tot = 0; $pale = 0; $bins = @{}
  for ($y = 0; $y -lt $bmp.Height; $y += $step) { for ($x = 0; $x -lt $bmp.Width; $x += $step) {
    $c = $bmp.GetPixel($x, $y)
    if ($c.A -lt 128) { continue }
    $mx = [Math]::Max($c.R, [Math]::Max($c.G, $c.B)); $mn = [Math]::Min($c.R, [Math]::Min($c.G, $c.B))
    if ($mx -le 8) { continue }                          # bake padding (black, or nearly)
    $tot++
    $low = (($mx - $mn) -lt 72) -or (($mx - $mn) / $mx -lt 0.35) -or ($mx -lt 100)   # white, grey, black, pastel, very dark
    if ($low) { $pale++ }
    $k = "{0},{1},{2}" -f [int]($c.R / 32), [int]($c.G / 32), [int]($c.B / 32)
    $bins[$k] = 1 + $bins[$k]
  } }
  $bmp.Dispose()
  if ($tot -eq 0) { continue }
  # the main colour: the most common colour cell; if it is black or very dark, the object counts as fully dull
  $main = ($bins.GetEnumerator() | Sort-Object Value -Descending | Select-Object -First 1).Key -split ','
  $mainMax = 32 * [Math]::Max([int]$main[0], [Math]::Max([int]$main[1], [int]$main[2])) + 16
  $r = [Math]::Round($pale / $tot, 3)
  if ($mainMax -lt 100) { $r = 1.0 }
  $res[$n] = $r
  Write-Output ("{0} {1}" -f $n, $res[$n])
}
$res | ConvertTo-Json | Set-Content -Encoding utf8 $Out
