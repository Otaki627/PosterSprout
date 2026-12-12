# Main colour (sRGB 0-1) of each mesh, for the v5 pop balls: the most common *vivid* colour cell of its baked
# BaseColor texture, averaged. Entries already in MainColors.json (v4's data) are kept as they are.
param([string]$List, [string]$Base, [string]$Out)
Add-Type -AssemblyName System.Drawing
$roots = Get-ChildItem "$env:USERPROFILE\Desktop\Blender" -Directory -Filter "UE_Export_*" | ForEach-Object { $_.FullName }
$known = Get-Content $Base -Raw | ConvertFrom-Json
$res = [ordered]@{}
foreach ($n in (Get-Content $List)) {
  if ($known.PSObject.Properties.Name -contains $n) { $res[$n] = $known.$n; continue }
  $t = "T_" + $n.Substring(3) + "_BaseColor.png"
  $f = $null
  foreach ($r in $roots) { $p = Join-Path $r "Textures\$t"; if (Test-Path $p) { $f = $p; break } }
  if (-not $f) { Write-Output "missing $n"; continue }
  $bmp = [System.Drawing.Bitmap]::FromFile($f)
  $step = [Math]::Max(1, [int]($bmp.Width / 128))
  $all = @{}; $vivid = @{}
  for ($y = 0; $y -lt $bmp.Height; $y += $step) { for ($x = 0; $x -lt $bmp.Width; $x += $step) {
    $c = $bmp.GetPixel($x, $y)
    if ($c.A -lt 128) { continue }
    $mx = [Math]::Max($c.R, [Math]::Max($c.G, $c.B)); $mn = [Math]::Min($c.R, [Math]::Min($c.G, $c.B))
    if ($mx -le 8) { continue }
    $k = "{0},{1},{2}" -f [int]($c.R / 32), [int]($c.G / 32), [int]($c.B / 32)
    $bin = if ((($mx - $mn) -ge 72) -and ($mx -ge 100)) { $vivid } else { $all }
    if (-not $bin.ContainsKey($k)) { $bin[$k] = @(0, 0, 0, 0) }
    $a = $bin[$k]; $a[0] += $c.R; $a[1] += $c.G; $a[2] += $c.B; $a[3] += 1
  } }
  $bmp.Dispose()
  $use = if ($vivid.Count -gt 0) { $vivid } else { $all }
  if ($use.Count -eq 0) { continue }
  $best = ($use.GetEnumerator() | Sort-Object { $_.Value[3] } -Descending | Select-Object -First 1).Value
  $res[$n] = @([Math]::Round($best[0] / $best[3] / 255, 3), [Math]::Round($best[1] / $best[3] / 255, 3), [Math]::Round($best[2] / $best[3] / 255, 3))
  Write-Output ("{0} {1}" -f $n, ($res[$n] -join ' '))
}
$res | ConvertTo-Json | Set-Content -Encoding utf8 $Out
