# Port spec: the picture's look (colour grade, hue unify, black lift, fog, back blur, exposure, lights)

Abbreviations:
- **H** = `Source/MyProject4/PosterRain.h`
- **CPP** = `Source/MyProject4/PosterRain.cpp`
- **UE** = `C:/Program Files/Epic Games/UE_5.6/Engine/...` (engine source, read-only)
- **DUMP** = `Web/tools/settings_dump.json` (dumped from the live map NewMap_Rain on 2026-12-07 11:18) and `Web/tools/scene_dump.json` (2026-12-07 01:51)

All of this is **frame-time / video-time agnostic**. None of these settings run in item time. `MotionTimeScale` (H:920) has no effect here. Nothing is animated. Every value is re-applied each frame (CPP:5226-5228), so a live tweak shows at once. Fog and DOF depend only on the camera and on positions.

---

## 0. Where it lives and when it runs

| What | Code |
|---|---|
| `ApplyCameraFocus()` (back blur and exposure compensation) | CPP:2427-2468 |
| `ApplyColorGrade()` (saturation, gamma, black lift, hue-unify material) | CPP:2321-2381 |
| `ClearColorGrade()` | CPP:2383-2402 |
| `ApplyFog()` | CPP:2404-2425 |
| `ApplyFixedCameraView()` (view target = CineCameraActor_0) | CPP:2470-2480 |
| Called in BeginPlay | CPP:2246-2251 |
| Called in OnConstruction, so the editor viewport matches | CPP:2313-2319 |
| Called every Tick | CPP:5223-5228 |
| EndPlay removes the runtime unify MID from the camera | CPP:2264-2267 |
| Hue-unify material asset | `Content/PosterRain/M_PosterColorUnify.uasset`. Built by the script `scratchpad/make_unify.py`; HLSL later updated by `scratchpad/update_unify.py`. Both scripts are in the same scratchpad as this spec. |

The camera is a **CineCameraComponent**: `FixedCamera` (H:1171), which is `CineCameraActor_0` in the map. Every post-process value lives in that camera's own `PostProcessSettings` with blend weight 1. The level has **no** PostProcessVolume, SkyLight or SkyAtmosphere: DUMP `other` is `{}`.

### UE render order (what to reproduce)
1. Lit scene in linear HDR. Lumen GI and Lumen reflections are on; shadows are virtual shadow maps (`Config/DefaultEngine.ini`).
2. **Exponential height fog**, mixed into the HDR scene colour. It uses radial distance from the camera.
3. **Cinematic (diaphragm) DOF** on HDR scene colour. It uses view-space depth.
4. Motion blur at UE defaults, plus TAA/TSR.
5. **Exposure**: manual exposure scale.
6. **Combined LUT**: sRGB→AP1, gamut expand, **ColorCorrectAll** (saturation, gamma, shadow offset), blue correction, **FilmToneMap**, AP1→sRGB, then the sRGB OETF.
7. **Blendable `M_PosterColorUnify`** at **BL_SceneColorAfterTonemapping**. It sees display-encoded colour in 0..1. Source: `make_unify.py` sets `blendable_location = BL_SCENE_COLOR_AFTER_TONEMAPPING`.

---

## 1. Settings (C++ name, Japanese DisplayName, defaults, live map values)

The "map value" column is what the user currently sees in UE (DUMP). **Use the map values for the web port**, and keep the header defaults as documentation.

| C++ (H line) | DisplayName / category | Header default | **Map value (DUMP)** | Clamp |
|---|---|---|---|---|
| `bBackBlur` (H:1082) | 奥をぼかす / かんたん設定\|9. ピント（奥のぼかし） | true | true | |
| `BlurFocusDistance` (H:1086) | ピントの距離（cm） / 9 | 1000 | 1000 | ClampMin 100; code uses `Max(100, v)` |
| `BlurStrength` (H:1090) | 奥のぼけの強さ / 9 | 1.0 | 1.0 | 0.05..10 |
| `CameraNormalAperture` (H:1175) | (no DisplayName) / Poster | 2.8 | 2.8 | ClampMin 0.5 |
| `bColorGrade` (H:1095) | 色味をととのえる / かんたん設定\|10. 色味 | true | true | |
| `GradeSaturation` (H:1099) | 鮮やかさ / 10 | **0.88** | **1.0** (see note) | 0..2 |
| `GradeDensity` (H:1103) | 色の濃さ / 10 | 0.94 | 0.94 | 0.5..1.5 |
| `ColorUnifyStrength` (H:1107) | 色数をまとめる強さ / 10 | **0.6** | **0.8** | 0..1 |
| `ColorUnifyCount` (H:1111) | まとめる色の数 / 10 | 6 | 6 | 2..24 (int) |
| `BlackLift` (H:1115) | 黒の浮かせ（黒を減らす） / 10 | **0.06** | **0.15** | 0..0.15 |
| `BlackTint` (H:1119) | 黒の色 / 10 | (0.25, 0.45, 1.0) linear | (0.25, 0.45, 1.0) | |
| `FogStrength` (H:1124) | もやの強さ / かんたん設定\|11. もや | 1.0 | 1.0 | 0..5 |
| `FogStartDistance` (H:1128) | もやが始まる距離（cm） / 11 | 800 | 800 | ≥0 |
| `FogBaseDensity` (H:1541) | (none) / Poster\|Fog | 0.9 | 0.9 | ≥0 |
| `FogBaseMaxOpacity` (H:1544) | (none) / Poster\|Fog | 0.75 | 0.75 | 0..1 |
| `RainFog` (H:1538) | / Poster\|Fog | null (auto-found) | ExponentialHeightFog_0 "PosterRainFog" | |
| `ColorUnifyMaterial` (H:1527) | / Poster | null (loads `/Game/PosterRain/M_PosterColorUnify`) | set | |

> Note: memory notes say the user chose 鮮やかさ 0.88, but the live map now has 1.0. The camera PP in DUMP also has `color_saturation.w = 1.0`. 強さ 0.8 and 黒の浮かせ 0.15 are later tweaks by the user. Put all of these in `config.js` so they can be changed. Default to the map values, and confirm with the user if in doubt.

Values in the fog actor itself, which ApplyFog does not touch (DUMP `fog`, also `Tools/PosterRain/update_rain_v2.py:24-29,208-216`):
- `fog_height_falloff` 0.001
- `fog_inscattering_luminance` (1.8, 1.8, 1.8)
- `directional_inscattering_luminance` 0, so there is no sun glow in the fog
- `fog_cutoff_distance` 0
- second fog density 0
- volumetric fog off
- actor Z = 290, which is the floor (GroundZ)

---

## 2. Colour grade 色味をととのえる (CPP:2321-2381)

### 2.1 What the C++ writes into the camera PP
```
On  = bColorGrade
PP.ColorSaturation = (1,1,1, On ? max(0, GradeSaturation) : 1)        // overridden only when On
PP.ColorGamma      = (1,1,1, On ? 1 / clamp(GradeDensity,0.5,1.5) : 1)
Lift = On ? clamp(BlackLift, 0, 0.15) : 0
PP.ColorOffsetShadows = (BlackTint.R*Lift, BlackTint.G*Lift, BlackTint.B*Lift, 0)   // override only if Lift>0
TintMax = max(BlackTint.R, BlackTint.G, BlackTint.B)
PP.ColorCorrectionShadowsMax = max(0.09, 0.09 + 2*Lift*max(0,TintMax))          // override only if Lift>0
```
With the map values this gives the following. DUMP `camera_pp` confirms it exactly.
- ColorSaturation.w = 1.0
- ColorGamma.w = 1/0.94 = 1.0638298
- ColorOffsetShadows = (0.0375, 0.0675, 0.15, 0)
- ShadowsMax = 0.39

With the header defaults, the same rules give:
- Saturation 0.88
- Gamma 1.0638
- Offset (0.015, 0.027, 0.06)
- ShadowsMax 0.21

When the camera changes, the old camera is reset by `ClearColorGrade` (CPP:2383-2402): sat/gamma 1, offset 0, ShadowsMax 0.09, unify MID removed. This does not matter for the web.

### 2.2 How UE applies those values (UE `Shaders/Private/PostProcessCombineLUTs.usf:88-136, 216-251`)
The input is **exposed linear scene colour**, converted to **AP1 (ACEScg)**. This runs before the tone curve.
```
ColorCorrect(c, sat, contrast=1, gamma, gain=1, offset):
  luma = dot(c, AP1_RGB2Y)                      // AP1_RGB2Y = (0.2722287168, 0.6740817658, 0.0536895174)
  c = max(0, mix(vec3(luma), c, sat))
  c = pow(c/0.18, 1)*0.18                       // contrast 1 = no-op
  c = pow(c, 1/ColorGamma)                      // = pow(c, GradeDensity) → pow(c, 0.94)
  c = c*1 + offset
ColorCorrectAll(c):
  Luma = dot(c, AP1_RGB2Y)                      // of the INPUT colour
  wS = 1 - smoothstep(0, ShadowsMax, Luma)
  wH = smoothstep(0.5, 1.0, Luma)               // HighlightsMin 0.5 / HighlightsMax 1.0 (defaults)
  wM = 1 - wS - wH
  return wS*CC(c, offset=OffsetShadows) + wM*CC(c, 0) + wH*CC(c, 0)
```
Shadows, midtones and highlights all get the same saturation and gamma here, so this reduces exactly to:
```
graded = CC(c, sat, gamma, offset 0) + (1 - smoothstep(0, ShadowsMax, Luma_in)) * ColorOffsetShadows
```
`ColorOffsetShadows` is an AP1 offset. Expressed in linear sRGB, (0.0375, 0.0675, 0.15) AP1 is about **(0.0095, 0.0705, 0.1633)**, so the lifted black is a slightly cyan-blue.

Matrices for GLSL (UE `ACES/ACESCommon.ush` sRGB→XYZ, Bradford D65→D60, XYZ→AP1; GLSL `mat3` is column-major, so these are written transposed):
```glsl
const mat3 SRGB_TO_AP1 = mat3(0.6130974, 0.0701937, 0.0206156,
                              0.3395231, 0.9163539, 0.1095698,
                              0.0473795, 0.0134524, 0.8698146);
const mat3 AP1_TO_SRGB = mat3( 1.7050510, -0.1302564, -0.0240034,
                              -0.6217921,  1.1408047, -0.1289690,
                              -0.0832589, -0.0105483,  1.1529723);
const vec3 AP1_Y = vec3(0.2722287168, 0.6740817658, 0.0536895174);
```

Steps UE also runs in the LUT at their defaults. None is overridden on the camera.
- **Gamut expand** (ExpandGamut 1.0): CombineLUTs.usf:224-249. It runs on the AP1 colour **before** ColorCorrectAll. It is **not** negligible on the saturated clay colours. Measured through the whole chain at exposure 0.7383:
  - pure-ish yellow sRGB (0.9, 0.6, 0.05) at 2× brightness: blue channel 122 → 94 /255
  - blue (0.1, 0.3, 0.9) at 2×: red channel 137 → 113
  - at 1× brightness: shifts of 3–12 levels

  Port it; it is cheap:
  ```glsl
  // ExpandMat = XYZ_2_AP1 * Wide_2_XYZ * AP1_2_sRGB (UE CombineLUTs.usf:236-246), written column-major for GLSL
  const mat3 EXPAND = mat3( 1.3704124, -0.0834335, -0.0257933,
                           -0.3292922,  1.0970927, -0.0986258,
                           -0.0636831, -0.0108614,  1.2036950);
  float l = dot(ap1, AP1_Y);
  vec3 chroma = ap1 / max(l, 1e-6);                 // UE divides with no guard; guard against black
  float d2 = dot(chroma - 1., chroma - 1.);
  float amt = (1. - exp2(-4. * d2)) * (1. - exp2(-4. * l * l));   // ExpandGamut = 1
  ap1 = mix(ap1, EXPAND * ap1, amt);
  ```
- **Blue correction** 0.6 around the tone curve: :256-283. It changes saturated colours by up to about 10 /255. Examples: the magenta (0.4, 0.05, 0.4) green channel goes 32 → 21, and green (0.2, 0.7, 0.2) red goes 127 → 124. It is optional; port it if the purples look off.
- **White balance**: default 6500 K, so a no-op.

### 2.3 Tone curve (UE Filmic, defaults, not overridden)
`FilmToneMap` is in UE `Shaders/Private/TonemapCommon.ush:105-220`. Defaults: Slope 0.88, Toe 0.55, Shoulder 0.26, BlackClip 0, WhiteClip 0.04. For these defaults the constants come out as:
```
ToeScale = 0.45, ShoulderScale = 0.78
ToeMatch = -0.3902772, StraightMatch = 0.9016409, ShoulderMatch = -0.6061863   (ShoulderMatch < ToeMatch → t is flipped)
[optional glow + red modifier in AP0, see below]
c = max(0, c)                                          // UE TonemapCommon.ush:172
per channel, AP1, after: lerp(dot(c,AP1_Y), c, 0.96)   // pre-desaturate
  L = log10(max(c, 1e-10))                             // guard: log10(0) is -inf (NaN risk on some GPUs)
  straight = 0.88*(L + StraightMatch)
  toe = (2*0.45) / (1 + exp((-2*0.88/0.45)*(L - ToeMatch)))
  sh  = 1.04 - (2*0.78) / (1 + exp((2*0.88/0.78)*(L - ShoulderMatch)))
  toe = L < ToeMatch ? toe : straight
  sh  = L > ShoulderMatch ? sh : straight
  t = saturate((L - ToeMatch)/(ShoulderMatch - ToeMatch)); t = 1 - t; t = (3-2t)t²
  out = mix(toe, sh, t)
then lerp(dot(out,AP1_Y), out, 0.93)   // post-desaturate
max(0, out) → AP1_TO_SRGB → max(0) → sRGB OETF (piecewise)
```
The "glow" and "red modifier" blocks at lines 145-167 (done in AP0) are optional:
- Glow is negligible here.
- The red modifier darkens saturated reds by about 10 /255. For example, (0.8, 0.1, 0.05) red goes 207 → 197.

Sample grey values. Input is the exposed linear grey; output is sRGB 8-bit. The first row is the **tone curve only**; the second row is **with the map's grade** (§2.1/§2.2: gamma 0.94, lift 0.15 blue, ShadowsMax 0.39). Both were recomputed with UE's formulas.

| Input | 0 | 0.02 | 0.05 | 0.18 | 0.5 | 1.0 | 1.33 | 2 | 4 | 8 |
|---|---|---|---|---|---|---|---|---|---|---|
| tone curve only | 0 | 16 | 44 | 118 | 191 | 221 | 230 | 239 | 249 | 254 |
| + grade (R,G,B) | (0,58,105) | (27,74,116) | (59,93,128) | (129,139,153) | 193 | 221 | 229 | 238 | 248 | 253 |

With the map's lift, pure black comes out as a clear blue-grey (0, 58, 105). This is a good check for the port.

three.js `ACESFilmicToneMapping` is a different curve: it applies `exposure/0.6` and is more contrasty. Either port the curve above, which is cheap and exact, or keep ACES and calibrate `toneMappingExposure` by eye against the reference frames in §8.

---

## 3. Hue unify 色数をまとめる (M_PosterColorUnify)

Material facts, from the uasset and `make_unify.py`:
- Domain PostProcess, BL_SceneColorAfterTonemapping
- SceneTexture PPI_PostProcessInput0 → Custom node input `C`
- ScalarParameter `Strength` (asset default 0.3)
- ScalarParameter `Count` (asset default 6)
- Custom node output (float3) → EmissiveColor

The C++ sets, every frame and only in game worlds (`World->IsGameWorld()`, CPP:2349-2380):
```
Strength = clamp(ColorUnifyStrength, 0, 1)   // map 0.8
Count    = clamp(ColorUnifyCount, 2, 24)     // 6
PP.AddBlendable(MID, 1.0)  (removed first, so it never stacks; never added in the editor world)
```
It is skipped when `bColorGrade` is off or Strength is 0.

**Exact HLSL** (Custom node `code`, from the uasset and `scratchpad/update_unify.py`):
```hlsl
float3 c = C.rgb;
float mx = max(c.r, max(c.g, c.b));
float mn = min(c.r, min(c.g, c.b));
float d = mx - mn;
if (d < 1e-4 || Strength <= 0) return c;
float s = d / max(mx, 1e-4);
float h;
if (mx == c.r) h = (c.g - c.b) / d;
else if (mx == c.g) h = 2.0 + (c.b - c.r) / d;
else h = 4.0 + (c.r - c.g) / d;
h = frac(h / 6.0);
float n = max(2.0, Count);

float k = saturate(Strength) * saturate(s * 2.0);
float h2 = frac(h - k * sin(6.2831853 * h * n) / (6.2831853 * n));
float3 rgb = saturate(abs(frac(h2 + float3(0.0, 2.0/3.0, 1.0/3.0)) * 6.0 - 3.0) - 1.0);
return mx * lerp(float3(1,1,1), rgb, s);
```
What it does:
- It works in HSV. V (= max) and S are kept exactly; only the hue moves.
- The map `h → h − k·sin(2πnh)/(2πn)` has attracting fixed points at h = m/n. For n = 6 these are red 0, yellow 1/6, green 1/3, cyan 1/2, blue 2/3 and magenta 5/6.
- Its slope at those points is 1−k, so hues there are compressed. The repelling points are at (m+½)/n.
- k = Strength·saturate(2S), so colours with less than 50 % saturation are pulled less, and greys (d < 1e-4) are not touched.
- Input is **display-encoded sRGB in 0..1**, after the tonemapper.

GLSL port: `frac`→`fract`, `saturate`→`clamp(x,0.,1.)`, `lerp`→`mix`. Use `uniform float uStrength, uCount;`. Run it **after** tone mapping and sRGB encoding, on the final 0..1 values. Use `mx == c.r` with exact float compares as in the HLSL.

---

## 4. Fog もや (CPP:2404-2425 + UE ExponentialHeightFog)

### 4.1 What the C++ writes
```
if RainFog is null: RainFog = first AExponentialHeightFog in the world   (the map's "PosterRainFog")
S = max(0, FogStrength)
Fog.FogDensity     = max(0, FogBaseDensity) * S                                  // 0.9
Fog.FogMaxOpacity  = 1 - pow(1 - clamp(FogBaseMaxOpacity, 0, 0.999), S)          // 0.75 at S=1; S=2 → 0.9375
Fog.StartDistance  = max(0, FogStartDistance)                                    // 800 cm
```
The other values (inscattering 1.8, falloff 0.001, height 290) are fixed in the actor; see §1.

### 4.2 UE fog maths
Sources: UE `Renderer/Private/SceneCore.cpp:401-406` (density and falloff are **/1000**), `Shaders/Private/HeightFogCommon.ush:192-200, 266-380`, and `FogRendering.cpp:82` (MinFogOpacity = 1 − MaxOpacity).
```
D  = FogDensity/1000   = 0.0009 per cm     F = FogHeightFalloff/1000 = 1e-6 per cm     H = 290
V  = receiver - cameraPos (cm); dist = |V|
if dist <= Start: no fog-in-range (ExcludeIntersectionTime ≥ 1 → RayLength ≤ 0 → T = 1)
t0 = Start/dist
RayLength = (1 - t0)*dist                      // = dist - Start
z0 = camZ + t0*V.z;  dz = V.z - t0*V.z
RayOrigin = D * 2^(-F*(z0 - H))
Fall = F*dz
LineInt = RayOrigin * ( |Fall|>eps ? (1 - 2^(-Fall))/Fall : ln2 - 0.5*ln2²*Fall ) * RayLength
T  = max( saturate(2^(-LineInt)), 1 - MaxOpacity )      // transmittance ("ExpFogFactor")
out = sceneHDR * T + Inscattering(1.8) * (1 - T)        // directional inscattering = 0, cutoff = 0
```
With falloff ≈ 0, which is exact to within 0.1 % here, this simplifies to:

**T = max( exp(−k·max(0, dist − Start)), 1 − MaxOpacity )** with k = D·(ln2)² = 0.0009·0.480453 = **4.324e-4 per cm**. That is **0.04324 per metre** in the web scene, whose units are metres (UE/100).

Fog colour is **1.8 linear, scene-referred and before exposure**. After exposure ×0.7383 it is 1.33 linear, which the filmic curve maps to about 230/255.

Numbers for the map values (S=1, Start 800, MaxOpacity 0.75). The camera is at about (-775, 71, 719). The scene spans 700–2900 cm. The backdrop `Plane2` (5000×5000 cm at X=3500) is about 4300 cm away.

| dist (cm) | ≤800 | 1000 | 1500 | 2000 | 2900 | ≥4006 |
|---|---|---|---|---|---|---|
| fog amount 1−T | 0 | 0.083 | 0.261 | 0.405 | 0.597 | 0.75 (cap) |

`dist` is the **radial** distance from the camera, not view depth. The fog is applied to the backdrop too, which therefore shows about 75 % fog colour. Translucent materials get fog in their own shader.

Pixels where no geometry is drawn are fogged as well, at full cap, because `fog_cutoff_distance` is 0. There is no sky, so their scene colour is 0. They come out as 1.8·0.75 = 1.35 linear before exposure, about 230/255. In three, `scene.background` is **not** fogged: set it to that same value (linear 1.35 through the look pass), or make sure the backdrop covers the whole frame on every screen shape.

### 4.3 three.js suggestion (r170)
Replace `THREE.ShaderChunk.fog_pars_vertex`, `fog_vertex`, `fog_pars_fragment` and `fog_fragment` before any material compiles:
- Pass the radial distance: `vFogDepth = length(mvPosition.xyz);` in metres. The view-space length equals the camera-to-point distance.
  - Do **not** use `worldPosition`. In r170 it is only declared when env map, shadow map, transmission or spot-light coords are on (`worldpos_vertex`), so many materials would fail to compile.
  - Stock `fog_vertex` uses `-mvPosition.z`, which is view depth and not what UE uses.
- In the fragment shader:
  ```
  float T = max(exp(-max(0., vFogDepth - fogNear) / fogFar), 1. - FOG_MAX_OP);
  gl_FragColor.rgb = mix(fogColor, gl_FragColor.rgb, T);
  ```
- three only uploads the stock fog uniforms (`fogColor`, `fogNear`/`fogFar` for `THREE.Fog`, `fogDensity` for `FogExp2`). Custom uniforms such as `uFogK` are **not** fed to built-in or GLB materials unless every material gets an `onBeforeCompile`. The simplest approach reuses `THREE.Fog`:
  - `scene.fog = new THREE.Fog(color, 8.0 /*start m*/, 1 / (0.04324·S) /*metres*/)`. Then `fogNear` is the start and `fogFar` is 1/k.
  - Bake `FOG_MAX_OP = 1 − 0.25^S` into the chunk text as a constant. The config is read at load, so no recompile is needed.
  - Keep `fog: true` on all materials, including GLB materials, which default to true.
- Fog colour 1.8 is linear and pre-exposure: `new THREE.Color().setRGB(1.8, 1.8, 1.8, THREE.LinearSRGBColorSpace)`. Values above 1 are kept as they are.

**Order matters.** In three.js `fog_fragment` runs after `tonemapping_fragment` **and** `colorspace_fragment`. Render through an EffectComposer to a HalfFloat target: when the target is not the screen, three turns off in-material tone mapping and writes linear. The fog then lands in linear HDR before exposure and tonemap, as in UE.

If you keep the plain renderer, the fog is mixed into the already tone-mapped and **sRGB-encoded** value. In that case the fog uniform must hold the *encoded* value: `setRGB(0.90, 0.90, 0.90, THREE.LinearSRGBColorSpace)`, which gives about 230/255. `new THREE.Color(0xe6e6e6)` would be converted to linear 0.79 and come out about 201/255. Expect slight differences in the mix as well.

---

## 5. Back blur 奥をぼかす (CPP:2427-2468)

### 5.1 What the C++ writes
```
NormalF = max(0.5, CameraNormalAperture)                    // 2.8
if bBackBlur && BlurStrength > 0:
    F = clamp(0.7 / BlurStrength, 0.05, 32)                 // BaseFStop 0.7 → f/0.7 at strength 1
    if Lens.MinFStop > F: Lens.MinFStop = F
    Focus = Manual, ManualFocusDistance = max(100, BlurFocusDistance)   // 1000 cm
else:
    F = NormalF; Focus = Disable                            // no DOF at all
// exposure compensation (physical camera exposure follows aperture):
OldF = max(0.01, Cine.CurrentAperture); OldOffset = 2*log2(OldF/NormalF); Offset = 2*log2(F/NormalF)
Cine.CurrentAperture = F
if |Offset-OldOffset| > 1e-4:
    Base = PP.bOverride_AutoExposureBias ? PP.AutoExposureBias - OldOffset : 0
    PP.AutoExposureBias = Base + Offset; override on
```
In the map: aperture 0.7, bias **4.44** (= base 8.44 − 4), Manual focus, 1000 cm (DUMP `camera_pp`). The compensation keeps the brightness the same whatever the blur setting, so **the web port must not tie brightness to blur strength**.

### 5.2 UE circle of confusion
UE `Renderer/Private/PostProcess/DiaphragmDOFUtils.cpp:100-226`. The CineCamera feeds:
- DepthOfFieldFstop = CurrentAperture
- FocalDistance = ManualFocusDistance
- SensorWidth = 25.46 mm

Camera (scene_dump): filmback 25.46 × 36 mm (portrait), focal 35.845 mm, horizontal FOV 39.104°, aspect 0.70722, output 764×1080.
```
SensorH = SensorW / aspect ≈ 3.599 cm ; f_v = 0.5*SensorH / tan(vFov/2) ≈ 3.583 cm
Dia∞   = f_v² / (N*(s - f_v))          = 3.583²/(0.7*(1000-3.583)) = 0.018406 cm
R∞_v   = Dia∞*0.5/SensorH              = 0.002557   (radius, as a fraction of view HEIGHT)
CocRadius(depth z) = R∞_v * (z - s)/z * BlurStrength(via 1/N)     // negative in front of focus
clamped to ±0.025 * viewWidth (r.DOF.Kernel.Max{Fore,Back}groundRadius); depth-blur terms off (defaults)
```
Here z is **view-space depth** in cm (not radial) and s = 1000 cm.

The 0.002557 above is only for s = 1000 cm. R∞ depends on the focus distance through `1/(s − f)`, so the general form is needed when ピントの距離 changes:
```
N    = clamp(0.7 / BlurStrength, 0.05, 32)
f    = 3.5845 cm                       // = 0.5*SensorW/tan(hFov/2) = the camera's focal length (35.845 mm)
SensorH = 3.599 cm                     // 2.546 / 0.70741 (764/1080)
R∞_v = f² / (N·(s − f)) · 0.5 / SensorH            // = 0.002557 at s=1000, N=0.7
     = 0.002557 · BlurStrength · (1000 − 3.58) / (s − 3.58)
```
**Web formula:** `cocRadiusPx = H_ue_px · R∞_v · (1 − s/z)`, clamped to `±0.025 · W_ue_px`, where `H_ue_px` / `W_ue_px` are the pixel height and width that UE's frame covers on screen:
- When the window is at least as wide as the poster (`aspect ≥ 0.7072`), `main.js` `resize()` keeps the UE vertical FOV. Then `H_ue_px` is the drawing-buffer height.
- When the window is narrower, `resize()` keeps the UE **horizontal** FOV, so the frame is taller than UE's. Use `H_ue_px = W_px / 0.7072`, which is smaller than the buffer height.

| z (cm) | 700 (front of floor) | 1000 | 1500 | 2900 | 4300 (backdrop) | ∞ |
|---|---|---|---|---|---|---|
| radius px @1080 high | −1.2 | 0 | 0.92 | 1.81 | 2.12 | 2.76 |

The blur is gentle at strength 1: under 3 px radius on a 1080-high frame. The near floor is very slightly soft as well. The background radius grows linearly with 奥のぼけの強さ (2.76·strength px at ∞). The 0.025·W cap is 19 px at 764 wide, so it is reached from about strength 7 (the UI allows up to 10). Apply the same cap in the web pass; do not cap at a fixed 8 px if strong settings must match.

### 5.3 Cheap three.js equivalent
- Render the scene to a target with a `DepthTexture`. A WebGL2 HalfFloat target with `samples: 4` on desktop gives AA, which UE gets from TAA.
- Run **one full-screen pass** on linear HDR, **before** exposure, grade and tonemap, matching UE's order.
- Linearise the depth to view z in cm (web metres ×100) and compute `r = H_ue_px·R∞_v·(1 − s/z)` with the general R∞_v and `H_ue_px` from §5.2. On a desktop window at least as wide as 0.7072, `H_ue_px` is the drawing-buffer height.
- Gather 12–16 taps on a golden-angle (Vogel) disc of radius `|r|`, capped at about 8 px.
- Weight each tap by `smoothstep(0, 1, |r_tap| − dist_tap + 0.5)`, i.e. "does this tap's own CoC reach me". This stops sharp foreground from smearing over the blurred background.
- Skip the pass when `|r| < 0.3` px (early out).
- Cost: one pass at full or half resolution. Use half resolution for the gather and a full-resolution composite with `mix(sharp, blurred, saturate(|r|−0.5))` if the GPU is weak.
- Alternative: three's `BokehPass` uses a linear depth-difference CoC (`(depth−focus)·aperture`), not thin-lens. It can be tuned to look close, but it is heavier and less faithful.
- Phones: **off**. The user already accepted "no back blur on phones" (memory `poster-rain-web.md`).

---

## 6. Exposure and other camera post-process

Camera PP overrides (DUMP `camera_pp.pp`, plus scratchpad `ei.log`):
- AutoExposureMethod **Manual**
- AutoExposureBias 4.44 (at f/0.7)
- bloom_intensity **0**
- vignette_intensity **0**
- lens_flare_intensity 1. This has no visible effect: the flare threshold is 8 and bloom is 0.
- The colour values from §2

Physical camera exposure is on (default). ISO 100 and shutter 1/60 are defaults.

UE manual exposure (UE `PostProcessEyeAdaptation.cpp:224-236, 364-374, 412, 508-509` and `PostProcessEyeAdaptation.usf:170-195`):
```
EV100 = log2(N² * 60 * 100/ISO)          // f/0.7 → log2(29.4) = 4.8777   (f/2.8 → 8.8777)
LuminanceMax = 0.78/LensAttenuation(0.78) = 1  (extended range on in DefaultEngine.ini)
ExposureScale = 2^Bias / 2^EV100 = 2^(4.44 - 4.8777) = 0.7383     (same at f/2.8 with bias 8.44; 2^-0.4377)
```
**Web: multiply linear HDR scene colour by 0.7383 right before the grade and tonemap**, with lights in UE photometric units (§7). If you keep other light units, calibrate one overall exposure instead.

Other UE defaults that affect the look slightly (not overridden; mention only):
- Local exposure contrast scales 0.8 (`DefaultEngine.ini` `r.DefaultFeature.LocalExposure.*=0.8`) flatten local contrast a little.
- Motion blur defaults.
- Lumen short-range AO.
- Film grain, chromatic aberration and sharpening are off by default.

---

## 7. Lights (scene_dump.json, `Config/DefaultEngine.ini`)

| Light | Values |
|---|---|
| DirectionalLight_1 | Stationary, rotation pitch **−46°**, yaw 0, roll 0, so it shines along +X and downward: UE dir (0.695, 0, −0.719). Intensity **8.4018 lux**, colour white (255,255,255). Cast shadows and source angle were not dumped; source angle is presumably the default 0.5357°. |
| PointLight_0 | Stationary, at UE (130, 80, 550). Intensity **20**; the map stores `ELightUnits::Candelas`, so this is 20 cd. Colour FColor (255, 253, 227), which is about linear (1.0, 0.982, 0.768). Attenuation radius not stored, so the default 1000 cm applies. |
| Sky light / atmosphere / PostProcessVolume | **None**. Ambient comes only from **Lumen GI** (`r.DynamicGlobalIlluminationMethod=1`) bouncing off the white floor and backdrop. Reflections use Lumen (`r.ReflectionMethod=1`). Shadows use VSM (`r.Shadow.Virtual.Enable=1`). |

The map file contains a `CastShadows` override on something. The dump does not say which actor or component, so it is unknown whether the sun casts shadows. In the reference frame (§8), shadows under objects are faint and soft.

Mapping to three.js r155+ (physical units by default; scene in metres):
- `DirectionalLight(0xffffff, 8.4)` placed at `toGL(-cos46°, 0, sin46°)·k`. This is what main.js already does for the direction.
- `PointLight(color linear(1,0.982,0.768), 20, 10 /*m*/, 2)` at `toGL(130,80,550)`. three's distance window `(1−(d/R)^4)^2` matches UE's inverse-square falloff with windowing.
- Lumen GI: approximate with a `HemisphereLight` (sky near-white, ground warm-white) or with `scene.environment` set to a PMREM of a plain white environment. Calibrate its strength against the reference.
- Exposure ×0.7383, then the §2 grade, then the §2.3 filmic curve.

---

## 8. Calibration references
UE preview frames of frame 450 are in this scratchpad (`a temporary working folder (not kept)/`). They are 764×1080 and have the grade, fog and blur applied.

| Frame | Time | What it shows |
|---|---|---|
| `new_0450.jpeg` | 12-06 23:41 | latest, black lift on |
| `cur_0450.jpeg` | 23:38 | |
| `graded_0450.jpeg` | 23:20 | |
| `before_0450.jpeg` / `before2_0450.jpeg` | | before the grade |
| `grade_ab.jpg`, `strong_ab.jpg`, `black_ab.jpg`, `bt_ab.jpg`, `final_ab.jpg` | | A/B sheets |

The overall look:
- near-white background and haze
- pastel floor stripes
- saturated clay objects
- far objects washed toward white
- dark areas lifted to a blue-grey (see the dark berry cluster at the centre bottom)

The scratchpad can be wiped. Copy these frames into `Web/tools/` if they are needed later.

---

## 9. Interactions with other systems
- **Removal fade** (M_Clay_Master_Fade, translucent): it gets fog per material in UE. In three, keep `fog: true` on faded materials.
- The hue unify and grade apply to **everything on screen**: items, crumbs/pop particles, globe, grass and backdrop. In the web build, page text and cards are HTML over the canvas and are not graded. That is correct, since in UE only the 3D frame exists.
- Fog and DOF depend only on camera distance and depth. Items high in the air (spawn ~900 cm above the floor) are farther away and get a little more fog and blur. No per-item logic exists.
- Nothing here depends on claims, obstacles or item state. There are no timers.

---

## 10. Current web port vs UE

| Area | Web now (`Web/js/main.js:14-33, 87-96`) | UE | Missing or different |
|---|---|---|---|
| Tone mapping | `ACESFilmicToneMapping`, exposure 1.0, in-material | UE Filmic after manual exposure 0.7383 | Different curve and scale |
| Colour grade (saturation 1.0 / gamma 0.94 / black lift 0.15 blue, ShadowsMax 0.39) | none | §2 | **Missing** |
| Hue unify (6 hues, 0.8) | none | §3 | **Missing** |
| Fog | none (`scene.fog` unset) | §4: start 8 m, k 0.0432/m, cap 0.75, colour 1.8 | **Missing** |
| Back blur | none | §5: f/0.7, focus 10 m | **Missing** (desktop only; off on phones as agreed) |
| Sun | `DirectionalLight` white, intensity **2.2**, correct direction, no shadows (`renderer.shadowMap` not enabled) | 8.4 lux, Lumen, VSM | Hand-tuned intensity; no shadows |
| Point light | intensity **1.2**, `decay 0` (no falloff), colour 0xfffde3, at the right position | 20 cd, inverse-square, radius 10 m | No falloff, different units |
| Ambient | `HemisphereLight(0xffffff, 0xd9d4e6, 1.6)` | Lumen GI, no sky light | Approximation (fine) |
| Backdrop | MeshBasic, colour forced white, `toneMapped=false` | Lit or unlit plane, 75 % fogged | With fog and a composer, `toneMapped` no longer matters. Calibrate the backdrop to the reference (~0.97 white). |
| Bloom / vignette | none | 0 / 0 | Same |
| AA | `antialias: !isPhone` | TAA/TSR | With a composer, set `samples` on the render target |
| GLB lights | stripped (`main.js:94-96`) | | OK |

---

## 11. Suggested three.js pipeline (all three r170 addons: EffectComposer, RenderPass, ShaderPass)
1. `renderer.toneMapping = NoToneMapping` (tone mapping moves to the pass), and keep `outputColorSpace = SRGBColorSpace`. Create an `EffectComposer` with a HalfFloat render target: `samples: isPhone ? 0 : 4`, plus a `depthTexture` when DOF is on.
2. `RenderPass` (scene). The fog happens here through the custom fog chunks (§4.3) in linear HDR.
3. Desktop only: a DOF `ShaderPass` (§5.3).
4. A single **PosterLookPass** `ShaderPass`, written straight to the screen:
   - `c *= 0.7383`
   - `ap1 = SRGB_TO_AP1*c`
   - gamut expand (§2.2, recommended)
   - grade (§2.2)
   - [blue correction, optional]
   - FilmToneMap (§2.3)
   - [inverse blue correction, optional]
   - `AP1_TO_SRGB`, clamp 0..1
   - sRGB OETF
   - hue unify (§3)
   - output

   Doing it all in one pass costs a single full-screen draw on phones too.

   This pass does its own sRGB encoding, so:
   - Do **not** add three's `OutputPass` after it; that would tone-map and encode a second time.
   - Do not put `#include <colorspace_fragment>` / `<tonemapping_fragment>` in its shader.
   - Make it the last pass (`renderToScreen`).
5. Put every value from §1 in `config.js` (grade, unify, black lift, fog, blur), using the map values: saturation 1.0, density 0.94, unify 0.8 / 6, lift 0.15, tint (0.25, 0.45, 1), fog strength 1, start 800, base density 0.9, base max opacity 0.75, inscattering 1.8, focus 1000, blur strength 1, exposure 0.7383.

### Open points / uncertainties
- The map's 鮮やかさ is 1.0 but the notes say 0.88. Confirm which one the site should use.
- Whether the sun casts shadows is not in the dump. The reference frames look nearly shadowless or very soft.
- Lumen bounce cannot be reproduced exactly. The ambient strength must be tuned by eye.
- The backdrop's emissive or lit value was not dumped. Tune it so the far background matches the ~0.97 white in the reference.

---

## Verification notes
I checked this spec claim by claim against `PosterRain.h/.cpp` (lines 1078-1130, 1168-1179, 1522-1548, 2246-2267, 2313-2480, 5223-5228), `settings_dump.json` / `scene_dump.json`, `make_unify.py` / `update_unify.py`, `Tools/PosterRain/update_rain_v2.py`, `Web/js/main.js` / `config.js`, and the UE 5.6 engine sources:
- `PostProcessCombineLUTs.usf`
- `TonemapCommon.ush`
- `ACESCommon.ush`
- `HeightFogCommon.ush`
- `FogRendering.cpp`
- `SceneCore.cpp`
- `DiaphragmDOFUtils.cpp`
- `PostProcessEyeAdaptation.cpp`
- `RenderUtils.h`
- `Scene.cpp`

The numbers were recomputed in `scratchpad/verify_look.py`, `verify_expand.py` and `verify_blue.py`.

These were confirmed as written:
- All the C++ formulas in §2.1, §3, §4.1 and §5.1, and their order
- The map and header values
- The derived camera PP values
- The ColorCorrect / ColorCorrectAll reduction
- The AP1 matrices and luma weights
- The FilmToneMap constants and the tone-only grey table
- The hue-unify HLSL
- The fog line integral (k = D·ln²2), the fog table and the cap distance
- The DOF CoC derivation and table at s = 1000
- EV100 and LuminanceMax
- The light directions and colours
- The current web state in §10

Corrections:
1. **Exposure scale**: the value is 0.7383, not 0.7385 (2^(4.44 − 4.8777) = 2^−0.4377). Fixed everywhere.
2. **Gamut expand (§2.2)** was called "small, can be skipped". Through the full chain it moves bright saturated colours by up to about 25–30 /255 in one channel, and by 3–12 at normal brightness. I added the exact formula and the EXPAND matrix (column-major) and marked it "recommended". I also quantified blue correction and the red modifier (about 10 /255 on magentas and reds; optional), and added both to the §11 pass order.
3. **Tone curve (§2.3)**: added the `max(0)` before pre-desaturation and a log10 guard. The grey table was tone-only without saying so. It is now labelled, with a second row that includes the map's grade; pure black becomes (0, 58, 105), which is a useful check.
4. **Fog in three.js (§4.3)**:
   - `worldPos` / `worldPosition` is not declared in most r170 material shaders. Use `length(mvPosition.xyz)` for the radial distance.
   - Custom `uFog*` uniforms are never uploaded to built-in or GLB materials. Reuse `THREE.Fog`'s `fogNear` (start) and `fogFar` (1/k), and bake the max opacity in as a constant.
   - `fog_fragment` also runs after `colorspace_fragment`. In the plain-renderer fallback the fog colour must be the encoded 0.90 set as raw linear, not hex `0xe6e6e6`, which would come out about 201/255.
   - Unfogged `scene.background`: UE fogs empty pixels to about 230/255.
5. **Back blur (§5.2/§5.3)**:
   - The web formula hard-coded R∞ for s = 1000 cm. I added the general `f²/(N(s−f))·0.5/SensorH` form, since ピントの距離 is adjustable.
   - "The 0.025 cap is never reached" is only true at strength 1. The cap is reached from about strength 7 (the UI allows 10), so the web pass should use the same cap instead of a fixed 8 px.
   - When the window is narrower than 0.7072, `main.js resize()` keeps the horizontal FOV, so the pixel scale must be `W_px/0.7072`, not the buffer height.
6. **§11**: the look pass does its own sRGB encoding, so it must be the last pass, with no `OutputPass` and no `colorspace_fragment`.

Checked and not an issue: the level sequence `LS_PosterRain` used to have un-keyed `CurrentAperture` / `ManualFocusDistance` tracks, which would have fought `ApplyCameraFocus`. They were removed on 2026-12-06 (`scratchpad/seq_focus.py`, `sf.log`). Only an un-keyed `CurrentFocalLength` 35.852 mm remains, a 0.02 % FOV difference that can be ignored.
