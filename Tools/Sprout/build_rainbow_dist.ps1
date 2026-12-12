# SPROUT floor: build the rainbow-line distance field (Windows PowerShell 5.1).
# 床の虹ラインの距離マップを作り直すスクリプト。
#   1) PNG -> RGBA (C#)  2) prep (python)  3) Dijkstra (C#)  4) PNG16 / JSON / BIN / preview (python)
# Then import into UE with sprout_floor_ue.py (headless).  / そのあと sprout_floor_ue.py で UE に取り込む。
param(
  [string]$Png = "$PSScriptRoot/floor_src/Bitworld3_export.png",   # 4096x4096 export of /Game/Artwork/Tex/Bitworld3
  [string]$Work = "$env:TEMP/sprout_floor_work",
  [string]$ContentSprout = "$PSScriptRoot/../../Content/Sprout",
  [double]$GuideCost = 1.0   # cost of grey-teal guide lines (1 = same as rainbow) / ガイド線のコスト
)
$ErrorActionPreference = "Stop"
$py = "C:/Program Files/Blender Foundation/Blender 5.0/5.0/python/bin/python.exe"
New-Item -ItemType Directory -Force $Work | Out-Null
$Work = (Resolve-Path $Work).Path.Replace([char]92, [char]47)
Add-Type -TypeDefinition (Get-Content "$PSScriptRoot/geodesic.cs" -Raw) -ReferencedAssemblies System.Drawing
[Geodesic]::DumpRGBA($Png, "$Work/rgba4096.raw")
$seed = & $py "$PSScriptRoot/rainbow_dist_post.py" prep $Work $GuideCost | Select-String "^SEED"
$parts = ($seed.ToString() -split ' ')
[Geodesic]::Run("$Work/cost2048.f32", 2048, 2048, 900.0/2048, [double]$parts[1], [double]$parts[2], 2.0, "$Work/dist2048.f32", "$Work/par2048.i32")
& $py "$PSScriptRoot/rainbow_dist_post.py" post $Work $ContentSprout
Copy-Item "$Work/T_SproutRainbowDist.png" "$PSScriptRoot/floor_src/T_SproutRainbowDist.png" -Force   # picked up by sprout_floor_ue.py
Write-Host "16-bit PNG: $PSScriptRoot/floor_src/T_SproutRainbowDist.png  preview: $Work/dist_preview.png"
