# Port spec: softness types and wobble, shape-shifters, grass sway, globe spin

Sources (all paths relative to `MyProject4/`):
- `Source/MyProject4/PosterRain.h` / `PosterRain.cpp` (manager, item, shape-shifter)
- `Source/MyProject4/SoftBody.h` / `SoftBody.cpp` (USoftBodyComponent, the "pseudo soft body")
- `Tools/SoftBody/setup_soft_body.py:35-53` (the HLSL of `MF_SoftBodyDeformation`, the vertex deformation used by every soft body, the grass included)
- Real level values: `Web/tools/scene_dump.json` (`manager` block) and **`Web/tools/settings_dump.json`** (from `dump_settings.py`; it exists and holds every manager property of the level). **The level overrides several C++ defaults of this area. Port the level values, not the defaults:**

  | Property | C++ default | **Level (settings_dump)** |
  |---|---|---|
  | `FallingWobble` 降ってくる物の揺らめき | 1 | **0.3** |
  | `OriginalJiggleIntensity` 元の物の揺らめき | 1 | **0.3** |
  | `WaterBalloonPerJelly` 水風船タイプの数 | 0.25 | **3.0** |
  | `JellyTune` (Strength, Speed, Duration) | (1, 1, 1) | **(0.4, 1, 1)** |
  | `WaterBalloonTune` | (1/3, 1, 1) | (0.3333, 1, 1) (same) |
  | `RubberTune` | (1, 1, 1) | (1, 1, 1) (same) |
  | `GrassSwayStrength` 草の揺れ幅 | 0.3 | **0.5** |
  | `MotionTimeScale` | 1/3 in level | 0.3333 |

  Same as the defaults in the level: `SoftIntensityForOthers 0.45`, `OriginalJiggleInterval (0.7, 1.8)`, `LandingShakeRadius 300`, `bJiggleFloorOriginals true`, `bPhysicsBounce true`, `bWalkAfterLanding true`, `bUniqueModels true`, `SoftPresetRules` (Mic→Jelly, Dia→Rubber, Ngt→WaterBalloon), `DefaultSoftPreset WaterBalloon`, `ShapeShiftMeshNames` (Pluteus, GreenSpiderCrab, CopepodBlue), `ShapeShiftInterval 5`, `bGrassSway true`, `GrassWindYaw 20`, `GrassSwayPeriod 2.6`, `FloorExcludes` (Grass, RedWeed, StemLeafy), `GlobeDegreesPerSecond 8`, `GlobeSpinAxis (0,0,1)`, `bSpinGlobeAroundBoundsCenter true`. (`ShapeShiftTargetNames` is not in the dump; assume the 45-name default.) Where a section below says "default", it means the C++ default; the **level** values are given next to it.
- Web port: `Web/js/item.js`, `main.js`, `config.js`, `util.js`.

## Time bases (read this first)

| Clock | What runs on it | Source |
|---|---|---|
| **Item time** = min(video dt, 0.25) × `TimeScale`. `TimeScale = clamp(MotionTimeScale (動きの速さ, level 1/3) × Bounce/Walk/FlutterTimeScale (all 1), 0.01, 10)` | Hand-made jiggle and wobble (`JiggleAge`, `WobbleAge`), every item state machine. | `PosterRain.cpp:592`, `:1841`, `:1281-1283` |
| **Soft-body time** = clamp(realDt, 1e-4, 0.1) × `SB.TimeScale` | The springs of every USoftBodyComponent. `SB.TimeScale` is the item `TimeScale` for items, `MotionTimeScale` for originals and shape-shifters, and **1** for grass. | `SoftBody.cpp:742-744`, `PosterRain.cpp:265,784,1105,4046,4188,4327` |
| **Video time** = plain `DeltaSeconds` (manager: unclamped; shifter: min(dt, 0.1)) | The manager timers: the 揺らめきの間隔 timers (TickJiggle, TickIdleItems), the shape-shift timers and the shrink/grow animation, the grass wind clock, the globe angle. Manager tick order: TickGlobe, TickJiggle, TickGrass, (prune dead items), TickIdleItems, TickContacts, TickPushedOriginals. | `PosterRain.cpp:5223-5236`, `:4407-4410` |

The web port: `main.js:366-369` gives `dt` (video time, clamped to 0.05) and `itemDt = dt * C.timeScale`. `config.js` still has `timeScale: 1/3`. The project memory says the user accepted **1/2** for the site. Whatever is chosen, soft bodies of items and originals must use that same scale.

---

## 1. Softness types (柔らかさ) and wobble

### 1.1 Which softness an object gets

1. **Name rules** (`SoftPresetRules`, set in the constructor `PosterRain.cpp:2177-2180`; the first matching prefix wins, `ResolveSoftPresetByName` `:4017-4027`):
   - `SM_Mic_` → **Jelly** (ゼリー)
   - `SM_Dia_` → **Rubber** (ゴム)
   - `SM_Ngt_` → **WaterBalloon** (水風船)
   - anything else (e.g. `SM_GeidaiKun_*`, the grass `SM_Grass*`, `SM_StemLeafy_Mic`) → `DefaultSoftPreset` = **WaterBalloon** (`PosterRain.h:1271-1272`).
   - `FPosterModel.bOverrideSoftPreset/SoftPreset` (`PosterRain.h:117-123`) can override per model. The export has no such field: assume none.
2. **Balancing jelly against water balloon** (`BalanceSoftPreset`, `PosterRain.cpp:3988-4005`). This applies only when the rule gave Jelly or WaterBalloon, so Rubber stays Rubber. Name no longer matters: the pooled Jelly and WaterBalloon objects are re-dealt so that balloon : jelly = `WaterBalloonPerJelly` (水風船タイプの数（ゼリー1に対して）, default **0.25**, `PosterRain.h:1003-1005`).
   ```
   R = max(0, WaterBalloonPerJelly); share = R/(1+R)            // 0.2
   N = balancedJelly + balancedBalloon + 1
   if floor(share*N + 0.001) > balancedBalloon: balancedBalloon++; return WaterBalloon
   else balancedJelly++; return Jelly
   ```
   With the C++ default (0.25), picks 1-4 are Jelly, the 5th is WaterBalloon, and the pattern repeats. **With the level value 3.0** (share = 0.75) the pattern is **Jelly, Balloon, Balloon, Balloon**, repeating: three balloons per jelly. An `SM_Ngt_` model can therefore become Jelly, and an `SM_Mic_` model can become a balloon.
   - A model with `bOverrideSoftPreset` skips balancing entirely (`cpp:3724`) and does not advance the counters.
   - Order of picks at start (`CollectOriginals`): first `AttachJiggle` for every floor original, in the shuffled order (sorted by actor name, then a Fisher-Yates shuffle with the manager `Random`), then the dropped floaters (sorted by actor name) through `SpawnItem`, then every rain item as it spawns.
   - The counters are shared by `AttachJiggle` (floor originals, `:4037`) and `SpawnItem` (rain and dropped floaters, `:3724`). They reset in `CollectOriginals` (`:2507-2508`), which runs at BeginPlay and at RestartRain.
   - Shape-shifters (`:4324`) and grass (`:4185`) use the raw name rule **without** balancing.

### 1.2 Per-type tune (FPosterSoftTune, `PosterRain.h:140-160`)

| Manager property (DisplayName) | Strength 揺れの強さ (0-3), default → **level** | Speed 揺れの速さ (0.2-4) | Duration 揺れが続く長さ (0.2-5) |
|---|---|---|---|
| `JellyTune` ゼリー（ぽよん）の揺れ方 (`h:1007-1009`) | 1 → **0.4** | 1 | 1 |
| `WaterBalloonTune` 水風船（ぷるぷる）の揺れ方 (`h:1011-1013`) | **1/3** → 1/3 | 1 | 1 |
| `RubberTune` ゴム（かため）の揺れ方 (`h:1015-1017`) | 1 → 1 | 1 | 1 |

`SoftTuneFor(preset)` returns the struct for these three presets and null for the others (`cpp:3963-3972`). `SoftStrength(preset) = max(0, tune.Strength)`, or 1 when there is no tune (`:3974-3978`).

**Strength** multiplies:
- (a) the soft-body `Intensity`;
- (b) the hand-made jiggle and wobble start amplitudes;
- (c) the contact squash, capped at 1.5.

**Speed and Duration** change the soft-body spring constants (`PosterApplySoftTune`, `cpp:297-324`) and the hand-made jiggle and wobble frequency and decay. With the default tunes (1, 1), `PosterApplySoftTune` returns at once and changes nothing. The full formula, for when the tunes are exposed:
```
if |Speed-1|<eps && |Duration-1|<eps: return
Sp = clamp(Speed,0.1,10); Du = clamp(Duration,0.1,10)
K0 = max(1, SpringStiffness); F0 = max(0.1, WobbleFrequency)
K  = clamp(K0*Sp*Sp, 1, 1000);  F = clamp(F0*Sp, 0.1, 20)
SpK = sqrt(K/K0); SpF = F/F0
SpringStiffness = K; WobbleFrequency = F; SurfaceWaveSpeed *= SpF
SpringCap = max(0.9*2*sqrt(K), SpringDamping*SpK)
WobbleCap = max(0.9*(0.45/0.6)*2*PI*F, WobbleDamping*SpF)
SpringDamping = min(SpringDamping*SpK/Du, SpringCap)
WobbleDamping = min(WobbleDamping*SpF/Du, WobbleCap)
```
It is applied after `ApplyPreset` and before `Intensity` and `TimeScale` are set (`cpp:262-265`, `:781-785`, `:4038-4039`, `:4325-4326`). **The grass never gets a tune** (`:4185`).

### 1.3 Soft-body presets (`SoftBody.cpp:64-106`; the fields are in `SoftBody.h:72-99`)

Only the three presets used in this scene are listed. VolumePreservation = 1, ImpactThreshold = 50 and MaxStretch defaults apply unless shown. ReferenceImpactSpeed = 800 (`SoftBody.h:188-190`).

| | Softness | SquashStr | StretchStr | MaxCompression | MaxStretch | WobbleAmp | WobbleFreq Hz | WobbleDamp /s | InertiaStr | SpringK | SpringC | WaveSpeed |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| WaterBalloon | 0.6 | 0.35 | 0.25 | 0.5 | 1.5 | 0.10 | 4 | 5 | 0.22 | 40 | 8 | 2 |
| Jelly | 0.8 | 0.40 | 0.30 | 0.45 | 1.5 | 0.12 | 5 | 1.6 | 0.20 | 60 | 2.6 | 3 |
| Rubber | 0.3 | 0.28 | 0.20 | 0.35 | 1.35 | 0.04 | 6 | 8 | 0.06 | 140 | 9 | 4 |

The physics-only fields matter for UE's Chaos bounce only:
- WaterBalloon: Mass 1, Restitution 0.45, Friction 0.4.
- Jelly: Mass 0.6, Restitution 0.35, Friction 0.5.
- Rubber: Mass 0.8, Restitution 0.8, Friction 0.9.

Derived "gain" (`SoftBody.cpp:595`): `Gain = Intensity * (0.35+0.65*Softness) / (0.35+0.65*0.6)`. Without Intensity this is Jelly 1.176, Balloon 1.0, Rubber 0.736.

### 1.4 Soft-body Intensity for each kind of object

Each cell is "C++ defaults → **level values**" (level: FallingWobble 0.3, OriginalJiggleIntensity 0.3, Strength Jelly 0.4 / Balloon 1/3 / Rubber 1).

| Object | Intensity formula | Jelly | Balloon | Rubber | SB.TimeScale | Source |
|---|---|---|---|---|---|---|
| Rain item, hand-made motion (walk, flutter, the hand-made bounce fallback, and a physics body after it becomes a walker) | `SoftIntensityForOthers(0.45) * FallingWobble * Strength` | 0.45 → **0.054** | 0.15 → **0.045** | 0.45 → **0.135** | item TimeScale | `cpp:3725-3726`, `:778-787`, `:1099-1107` |
| Rain item while a Chaos physics body (UE Bounce with `bPhysicsBounce=true`) | `FallingWobble * Strength` | 1.0 → **0.12** | 0.333 → **0.1** | 1.0 → **0.3** | item TimeScale | `cpp:3727`, `:262-266` |
| Floor original (AttachJiggle) | `OriginalJiggleIntensity * Even * Strength`, where `Even = clamp(0.12/max(0.02,WobbleAmp),1,3) * clamp(25/Size,1,2)` and `Size = max(1, max scaled half-extent of the mesh bounds (cm))`. There is no upper clamp in code. | 1×sizeF → **0.12×sizeF** | 0.4×sizeF → **0.12×sizeF** | 3×sizeF → **0.9×sizeF** | MotionTimeScale | `cpp:4029-4051` |
| Shape-shifter | `0.9 * Strength(preset of current mesh)` | 0.9 → **0.36** | 0.3 → 0.3 | 0.9 → 0.9 | MotionTimeScale | `cpp:4321-4333` |
| Grass | 1 (it does not affect the wind sway) | n/a | 1 (Balloon preset) | n/a | **1** | `cpp:4183-4189` |

(sizeF = `clamp(25/Size, 1, 2)`.) The item `SoftIntensity` is 0 when FallingWobble is 0, and then **no** kinematic soft body is set up for the item at all (`cpp:778`, `:1099`).

Settings involved:
- `SoftIntensityForOthers`: no DisplayName, `h:1274-1276`, 0-1, default 0.45.
- `FallingWobble` 降ってくる物の揺らめき: `h:991-993`, 0-2, default 1, **level 0.3**.
- `OriginalJiggleIntensity` 元の物の揺らめき: `h:995-997`, 0-3, default 1, **level 0.3**.

`FallingWobble = 0` means the items get no soft body (`cpp:778`, intensity 0) and no idle pokes (`:4574`). The hand-made jiggle **is not** scaled by FallingWobble: only by the tune Strength (level: Jelly 0.4, Balloon 1/3, Rubber 1). So in the level the hand-made squash/rocking is the dominant visible wobble of a walker; its soft body (Intensity ≈ 0.05-0.14) is subtle.

### 1.5 Hand-made squash and rocking on items (APosterRainItem)

Per-item state (`h:556-617`):
- `JiggleAmp`, `JiggleAge` (starts at 10)
- `WobbleAmp` (degrees), `WobbleAge` (starts at 10), `WobbleAxis` (radians)
- `ContactLeft`, `ContactDuration`, `ContactAmp`
- `JiggleFreqFactor = rand(0.85, 1.18)` (`cpp:707`)
- `KeptSoftStrength = max(0, tune.Strength)`, `KeptSoftSpeed`, `KeptSoftDuration` (`cpp:738-742`). Without a tune: 1, 1, 1. Level: Jelly 0.4, Balloon 1/3, Rubber 1 (Speed/Duration all 1).

Item constants: `MaxSquash = 0.34`, `JiggleDamping = 6.5`, `JiggleFrequency = 4.2` Hz, `LandingWobble = 9` degrees (`h:353-375`, no DisplayNames).

```
startJiggle(a):  JiggleAmp = clamp(a * KeptSoftStrength, -0.5, 0.5); JiggleAge = 0          // cpp:878-882
startWobble(d):  WobbleAmp = clamp(d * KeptSoftStrength, -35, 35); WobbleAge = 0;
                 WobbleAxis = rand(-PI, PI)                                                // cpp:884-889
jiggle():  if |JiggleAmp|≈0: 0
           Sp = clamp(KeptSoftSpeed,0.1,10); Du = clamp(KeptSoftDuration,0.1,10)
           JiggleAmp * (1-exp(-JiggleAge*60)) * exp(-JiggleAge*JiggleDamping*Sp/Du)
                     * cos(JiggleAge*2PI*JiggleFrequency*JiggleFreqFactor*Sp)           // cpp:891-903
Pose (cpp:1492, 1509-1516):   Sz = 1 - jiggle()   (then volume kept: Fy = 1/sqrt(Sz*Sx), Fx = Sx*Fy)
   if WobbleAmp > 1e-4:
     W = WobbleAmp * exp(-WobbleAge*2.8*Sp/Du) * sin(WobbleAge*2PI*1.6*JiggleFreqFactor*Sp)
     tiltPitch += W*cos(WobbleAxis); tiltRoll += W*sin(WobbleAxis)     // tilt about the bottom centre
Bounce contact (cpp:947-949):  ContactAmp = MaxSquash * max(0.3, N) * min(KeptSoftStrength, 1.5)
```
`JiggleAge` and `WobbleAge` advance in item time (`cpp:1282-1283`).

Triggers (all in item time):

| Event | Calls | Source |
|---|---|---|
| Bounce impact | `startWobble(9*max(0.25,N))`. If it comes to rest: `EnterWaking(N)`. Otherwise contact squash, then `startJiggle(-ContactAmp*0.5)` when it leaves the floor. | `cpp:930-956`, `:1427` |
| EnterWaking(N) (every landing that walks) | `startJiggle(0.34*max(0.35,N))`, `startWobble(9*0.7)` | `cpp:997-998` |
| Flutter landing | `EnterWaking(max(N,0.35))`, then `startWobble(9*0.8)` | `cpp:965-968` |
| Wake hop lands (u ≥ 0.65) | `startJiggle(0.16)` | `cpp:1455` |
| Knock (contact "pon"; only when landed and not removing) | Checked in this order: while held (bHold): `startJiggle(-0.34*0.3)`, `startWobble(5.4)` and nothing else. A physics body: only `body.SB.AddWobble(0.8)` plus the impulse (no hand-made jiggle). Hand-made: `startJiggle(-0.34*0.4)`, `startWobble(9)`, `SB.AddWobble(0.8)`. | `cpp:362-399` |
| Poke(s) (idle tremble; s > 0, not removing) | Physics body: only `body.SB.AddWobble(s)`. Hand-made: `startJiggle(0.34*0.3*s)`, `SB.AddWobble(s)`. Note that s already contains FallingWobble (§1.6) and the SB Intensity contains it again. | `cpp:429-448` |
| HandleImpact with a soft body | `SB.AddImpact(Pos /*bottom centre*/, up, speed)`, where speed = impact speed in cm/s (item time). Flutterers use `max(speed, 350)`. | `cpp:978-983` |
| Physics body becomes a walker while still wobbling | `SB.AddWobble(0.4)` | `cpp:490-495` |

### 1.6 The 揺らめき timers (manager, video time)

`OriginalJiggleInterval` 揺らめきの間隔（秒） = **(0.7, 1.8)** (`h:999-1001`). Every timer uses `Lo = max(0.05, min(x,y))` and `Hi = max(Lo, max(x,y))`.

- **Floor originals** (`TickJiggle`, `cpp:4237-4254`). Each original keeps its own timer, which starts at `rand(0, max(0.1, OriginalJiggleInterval.Y))` (`:4050`; the raw `.Y`, not `Hi`, so it differs only if X > Y). When the timer reaches 0: `SB.AddWobble(rand(0.35,0.75))`, then the timer is set to `rand(Lo,Hi)`. Hidden or vanishing originals are skipped.
- **Shape-shifters** (`cpp:4255-4262`). On each frame, with probability `dt / max(0.1, 0.5*(Lo+Hi))` (that is dt/1.25): `SB.AddWobble(rand(0.35,0.75))`.
- **Resting fallen items** (`TickIdleItems`, `cpp:4571-4603`). This applies only when `FallingWobble > 0` and the item `HasLanded() && IsIdle()` and is not removing. Each item has a timer that is created the first time it qualifies, at `rand(0,Hi)`, and is dropped when the item is removed. When it fires: `Poke(min(1, rand(0.35,0.75)*FallingWobble))` (level: 0.105-0.225), then the timer is set to `rand(Lo,Hi)`.
  - **Note:** `IsIdle()` is `State == Resting` for hand-made items, and `body.SB.IsResting()` for a physics body (`:420-427`). With `bWalkAfterLanding = true` (the level), walkers never become Resting. So in UE **walkers do not get idle pokes**. Only physics bodies whose soft body has gone to rest (e.g. stuck on top of something, so they never convert to walkers) still get them.
- All of these manager timers draw from one shared `JiggleRandom` stream (seeded `RandomSeed*7+3` with the fixed seed), which also gives the PhaseSeeds of floor originals and grass and the grass phases.
- **Landing shake** (`ShakeNear`, `cpp:4265-4283`, called from `HandleLanding` `:3801` with strength 1 at the item's actor location, on every item's first landing, dropped floaters included). Every floor original's soft body (enabled, owner not hidden) within `LandingShakeRadius = 300` cm gets `AddWobble(1 - d/300)`, with d = the 2D distance from the original's **actor location** (its current, possibly wandered position) to the landing point.
- **Bumped original** (`PushOriginal`, `cpp:4622-4625`): `AddWobble(0.9)`.

### 1.7 USoftBodyComponent: what it does (for a vertex shader or a scale-and-shear imitation)

**Visible effect.** The object is not rigid. On a landing it flattens about its bottom and bulges sideways, keeping its volume. It springs back, overshoots and rings for a while: a long slow "boing" for Jelly, a short one for Rubber. Its skin also "breathes" (a radial swell), and a ripple runs over the surface from the impact point. When it starts, stops or turns, its top lags and sloshes like liquid inside. In the air it stretches along its velocity. All of this is per-vertex World Position Offset; nothing is re-meshed.

**State** (`SoftBody.h:359-393`):
- `SquashQ`, `SquashV`, `SquashAxis` (starts up), `ContactNormal` (up), `ContactAge` (starts at 100)
- `BreathQ`, `BreathV`
- `SwayQ` and `SwayV` (vec3, world cm)
- `RippleAmp`, `RippleOriginLocal`, `WaveTime`
- `StretchAmount`, `StretchDir` (up)
- `AccelLowPass` (vec3), `PrevVelocity`, `PrevPosition` (visual centre), `PrevBodyQuat`
- `PhaseOffset = rand(0, 2PI)` from PhaseSeed (`cpp:247-248`)
- `Radius = max over visual meshes of max(scaled half-extent)` (`cpp:331`)
- `bResting`, `RestTimer`, and the pending impact (point, normal, max speed of the frame).

**Inputs**
```
AddImpact(point, normal, speed):          // cpp:562-575
  ContactNormal = normalize(normal); ContactAge = 0
  keep the largest pending impact of the frame (point, normal, speed); wake
AddWobble(s):                             // cpp:577-584
  S = clamp(s,0,1)*Intensity; W = 2PI*WobbleFrequency
  BreathV += S*WobbleAmplitude*W
  RippleAmp = min(0.3, RippleAmp + S*WobbleAmplitude); wake
ProcessImpact(point, normal, speedN):     // cpp:586-629, runs inside the tick
  if speedN < ImpactThreshold: return
  N = clamp((speedN-ImpactThreshold)/max(1, 800-ImpactThreshold), 0, 1)
  Gain = Intensity*(0.35+0.65*Softness)/0.74
  Kick = N*SquashStrength*Gain
  SquashAxis = |SquashQ|>0.01 ? normalize(sign-aligned(old)*|SquashQ| + normal*Kick) : normal
  SquashV += Kick*sqrt(SpringStiffness)*1.5
  BreathV += N*WobbleAmplitude*Gain*(2PI*WobbleFrequency)*0.6
  RippleAmp = min(0.3, RippleAmp + N*WobbleAmplitude*Gain)
  RippleOriginLocal = inverse(bodyQuat) * (point - visualCentre)
```

**Tick** (`cpp:734-861`; every item, original and shifter has one). `body quat` is the item actor's yaw for items, the mesh's rotation for originals, and the Pivot for shifters.
```
realDt = clamp(dt,1e-4,0.1); Ts = max(0.01,TimeScale); Dt = realDt*Ts
C = visual centre (mesh bounds centre in world, so it moves with hops, lifts and tumble)
Vel = (C - PrevPosition)/realDt         (kinematic; a physics body uses its rigid-body velocity)
if resting: if |Vel|/Ts > 5: wake; return
VelN = Vel/Ts; speedN = |VelN|
// inertia (liquid lag)
if hasPrev: dV = VelN - PrevVelocity/Ts; dV.z = 0 (kinematic) | dV -= gravity*Dt (physics)
   A = dV/max(1e-4,Dt); AccelLowPass = lerp(AccelLowPass, A, 1-exp(-Dt/0.3))
   SwayV += -(A-AccelLowPass)*Dt / 800 * InertiaStrength*Intensity*(0.35+0.65*Softness)/0.74 * Radius * (2PI*WobbleFreq*0.45)
// air stretch
CW = exp(-ContactAge*8)
target = StretchStrength*Intensity*clamp(speedN/800,0,1)*(1-CW)
StretchAmount += (target-StretchAmount)*clamp(Dt*10,0,1); if speedN>1: StretchDir = VelN/speedN
if ContactAge >= 0.2: SquashAxis = (bodyQuat*inverse(PrevBodyQuat)) * SquashAxis
if pending: ProcessImpact(...)
StepSprings(Dt); ContactAge += Dt
write deformation
rest check: Energy = |SquashQ-Sag| + |SquashV|/sqrt(K) + |BreathQ| + |BreathV|/(2PI f)
      + (|SwayQ| + |SwayV|/(2PI f 0.45))/max(1,Radius) + RippleAmp + StretchAmount
   still = kinematic ? speedN<2 : (!awake || speedN<4)
   if Energy<0.003 && still && WindOffset≈0 for >0.5 s real: rest
   (zero everything, SquashQ = Sag; a kinematic body then dozes: it ticks every 0.25 s only to check
    the wake rule above, and AddImpact/AddWobble wake it at once)
PrevVelocity = Vel (raw, not /Ts); PrevPosition = C; PrevBodyQuat = bodyQuat
```
`ProcessImpact` does nothing while `EnableSoftBody` is false (a shifter between changes, a removing item).

**StepSprings** (`cpp:631-675`). It uses sub-steps of at most 1/240 s (up to 64), with the semi-implicit oscillator `V += (-w²(X-eq) - 2·d·V)·h; X += V·h` (`cpp:48-54`).

| Spring | w (rad/s) | d (envelope decay /s) | Equilibrium | Clamp |
|---|---|---|---|---|
| Squash `SquashQ` (compression fraction along SquashAxis; negative = stretch) | sqrt(SpringStiffness) | SpringDamping/2 | `Sag = 0.06*Softness*Intensity` while ContactAge < 0.2, else 0 | [1-MaxStretch, MaxCompression]. At a limit, kill the outward velocity. |
| Breath `BreathQ` (radial swell fraction) | 2PI·WobbleFreq | WobbleDamping | 0 | ±0.3 |
| Sway `SwayQ` (vec3 cm, top displacement) | 0.45·2PI·WobbleFreq | 0.6·WobbleDamping | **WindOffset** (grass), else 0 | Magnitude ≤ max(0.6·Radius, 1.3·\|WindOffset\|). On clamp: SwayV *= 0.5. |

After the sub-steps: `RippleAmp *= exp(-WobbleDamping*Dt)`, `WaveTime += Dt`. While touching (ContactAge < 0.2), `SquashAxis` is pulled toward ±ContactNormal by `1-exp(-12·Dt)`.

Example frequencies (soft-body time; at a time scale of 1/3, divide by 3 for video Hz):

| | Squash | Breath | Sway |
|---|---|---|---|
| Jelly | √60 = 7.75 rad/s (1.23 Hz), decay 1.3/s: a long boing | 5 Hz, decay 1.6/s | 2.25 Hz |
| Balloon | 1.0 Hz, decay 4/s | 4 Hz, decay 5/s | |
| Rubber | 1.9 Hz, decay 4.5/s | 6 Hz, decay 8/s | |

**Deformation written to the material** (`WriteDeformation`, `cpp:863-947`; HLSL in `setup_soft_body.py:35-53`):
```
S  = 1 - SquashQ;              P  = (1/sqrt(max(0.05,S)))^VolumePreservation
Sv = min(1+StretchAmount, MaxStretch); Pv = (1/sqrt(Sv))^VolumePreservation
AxisScale(n,s,p,v) = p*v + (s-p)*n*dot(n,v)
M = AxisScale(SquashAxis,S,P, AxisScale(StretchDir,Sv,Pv, ·))      // 3x3, volume-keeping
CW = exp(-8*ContactAge)
pivot = meshCentre - ContactNormal * halfSizeAlong(ContactNormal) * CW   // bottom while touching, centre in the air
rippleK = WobbleFreq / max(0.1, SurfaceWaveSpeed)
ripplePhase = (2PI*WobbleFreq*WaveTime + PhaseOffset) mod (2PI*64)
rippleOrigin = bodyQuat * RippleOriginLocal + (visualCentre - meshCentre)
// per vertex (world space, p = vertexWS - boundsCentreWS):
off  = (M - I) * (p - (pivot - boundsCentre))
R    = max(Radius, 1)
r    = p - (meshCentre - boundsCentre)            // from the visual centre
off += r * BreathQ
Hs   = (SwayHeight > 0) ? SwayHeight : R          // SwayHeight is only set with wind (grass)
h    = saturate(r.up / Hs * 0.5 + 0.5)            // 0 at the bottom, 1 at the top
off += SwayQ * h*h
if SwayHeight > 0: off.up -= min(|SwayQ.horizontal|^2 * h^3 / (3*Hs), 1.2*Hs*h)   // grass tip droops as it leans
d    = |r - rippleOrigin| / R
off += vertexNormalWS * (RippleAmp * R * sin(ripplePhase - 2PI*rippleK*d))
off *= enabled ? 1 : 0
```
The matrix formula does not depend on the coordinate system. It can be computed directly in three.js space: GL = (UE.x, UE.z, UE.y)/100, so UE "up" (z) becomes GL y, and cm become m.

**UE's own cheap fallback** (`cpp:902-917`), used when a material lacks the soft-body function. It is a good choice for phones. For each local mesh axis `a` (unit world vector Ax_a):
```
scale[a] = originalScale[a] * clamp(dot(Ax_a, M·Ax_a) * (1+BreathQ), 0.3, 2)
```
This gives no pivot, ripple or sway. The sway could be added as a shear on a wrapper group: shear the top by SwayQ·h².

**Typical sizes for a walker.** With the C++ defaults, a Jelly walker (Intensity 0.45) landing a flutter (speed 350): N = 0.4, Kick ≈ 0.4·0.4·0.45·1.176 ≈ **8.5 % squash**, ringing at 1.23 Hz of item time. A Jelly physics body (Intensity 1) hit at 750 cm/s: N ≈ 0.93, Kick ≈ 0.44, close to MaxCompression 0.45 (a strong splat). The air stretch is up to StretchStrength·Intensity = 30 %.
**With the level values** these shrink a lot: the Jelly walker has Intensity 0.054, so Kick ≈ **1 %**; a Jelly physics body (Intensity 0.12) at 750 cm/s gets Kick ≈ 5 %; a Rubber one (0.3) ≈ 0.93·0.28·0.3·0.736 ≈ 5.8 %; the air stretch is at most 3.6 % (Jelly body) / 6 % (Rubber body). Floor originals: Rubber 0.9×sizeF is the strongest; Jelly and Balloon originals are 0.12×sizeF.

Note for walkers on a flat floor: hand-made items call AddImpact only at landings. ContactAge then grows, so after about 0.2 s of soft time the sag equilibrium is gone. After about 0.5 s the squash pivot has moved from the bottom to the centre. Reproduce this as is.

### 1.8 Interactions
- Removal: a removing item has its soft body disabled and its deformation zeroed (`cpp:1754-1758`). Vanishing originals have theirs destroyed (`:2812-2826`), as do vanishing physics bodies (`:1998-2003`).
- The physics body's landing fires `HandleBodyImpact` → `NotifyLanded` (`cpp:326-354`). A physics body that comes to rest becomes a walker with a fresh kinematic soft body that keeps the preset, tune and seed (`cpp:1064-1112`).

### 1.9 What the web port has and lacks (area 1)

Has (`item.js`):
- `startJiggle` (327), `jiggle()` (329-333), the wobble tilt (342-346), the contact squash (220-224, 363-366), and every trigger in 1.5 except Knock and Poke.

Differs or missing:
- No softness type at all: no name rules, no jelly/balloon balancing (level: 1 jelly : 3 balloons), no tunes. `startJiggle` and `startWobble` do not multiply by Strength. `startWobble` has no ±35 clamp. `contactAmp` lacks `*min(strength,1.5)`. So with the level tunes **jellies should be 0.4× and water balloons 1/3× as wobbly as today's web items** (rubber 1×), and today they are not.
- `jiggle()` and the wobble lack `JiggleFreqFactor` (rand 0.85-1.18) and the Speed/Duration factors.
- **No soft-body deformation**: no squash about the bottom, breathing, ripple, liquid lag or air stretch.
- No 揺らめき timers, ShakeNear, Poke or Knock wobble.
- The bounce is the hand-made UE fallback, not Chaos. In UE the poster's bouncers are physics bodies with soft Intensity `FallingWobble×Strength` (level 0.12 / 0.1 / 0.3) and **no** hand-made squash while they are bodies.

---

## 2. Shape-shifters (変身, APosterRainShapeShifter)

### Settings
| C++ | DisplayName | Default | Source |
|---|---|---|---|
| `ShapeShiftMeshNames` | 変身する物（メッシュ名） | `SM_Mic_Pluteus`, `SM_Ngt_GreenSpiderCrab`, `SM_Mic_CopepodBlue` (the level has the same) | `h:1041-1044` |
| `ShapeShiftTargetNames` | 変身先の候補（メッシュ名） | 45 bright models (`h:1046-1060`). All 45 are in `export_info.json`. | `h:1046-1060` |
| `ShapeShiftInterval` | 変身の間隔（秒） | 5 (clamp ≥ 0.5) | `h:1062-1064` |
| `bUniqueModels` | 同じ物を同時に出さない | true | `h:888-890` |

### Which spots (`CollectOriginals`, `cpp:2526-2578`, `:2657-2703`)
- The candidates are original StaticMeshActors that are not the globe and not hidden. Grass-excluded names are skipped first, then `WalkObstacles` actors, then any mesh name that does not start with one of `OriginalNamePrefixes` (SM_Mic_, SM_Dia_, SM_Ngt_, SM_GeidaiKun_).
- They must pass the same floor tests as floor objects:
  - over the WalkArea, or a visible floater within `FloatingEdgeMargin`;
  - not sunk more than 50 cm unless visible.
- If the mesh name **exactly** equals a listed name and that name has not been taken yet, the actor becomes a shift target. There is one shifter per listed name. It is taken *before* the floor/floating split, so it is never dropped, wandered, replaced or counted.
- Targets are sorted by actor name. In this level that gives:

| k | Actor | Model | Location | Yaw | Scale |
|---|---|---|---|---|---|
| 0 | StaticMeshActor_211 | CopepodBlue | (-210,-60,290) | 50 | 0.5 |
| 1 | StaticMeshActor_257 | Pluteus | (120,-220,285) | -68 | 0.8 |
| 2 | StaticMeshActor_297 | GreenSpiderCrab | (10,130,280) | 100 | 0.5 |

- **Pool**: every `Models[].StaticMesh` that is not floor-excluded, restricted to `ShapeShiftTargetNames` when at least 2 of them are present (they are: 45).
- First timer: `Interval*(k+1)/N`, which is **1.667 s, 3.333 s and 5.0 s** (video time), so they take turns (`cpp:2699`).

### State (`h:779-787`)
`Pool`, `R` (seeded random), `BottomCenter`, `Yaw` (yaw only), `TargetLongest`, `MeshScale`, `Interval`, `Timer`, `PhaseAge`, `Step` (0 showing, 1 shrinking, 2 growing), the current mesh, and a SoftBody.

### Start (`StartShift`, `cpp:4346-4379`)
```
T = original mesh component transform; MB = mesh bounds (local)
Center = T * MB.origin; Ext = MB.extent * |T.scale|
BottomCenter = (Center.x, Center.y, Center.z - Ext.z)
TargetLongest = 2*max(Ext)                // Copepod 79.8, Pluteus 147.2, Crab 89 cm
Yaw = T.yaw (pitch/roll dropped)
applyMesh(originalMesh); applyPose(1); setupWobble(); hide the original; Step=0; Timer=Interval
```

### Same size for every model (`ApplyMesh`/`ApplyPose`, `cpp:4381-4405`)
```
MeshScale = TargetLongest / max(1, 2*max(newMesh.bounds.extent))      // longest side kept equal, uniform scale
applyPose(s): K = MeshScale*max(0.001,s)
   localBottom = (MB.origin.x, MB.origin.y, MB.origin.z - MB.extent.z)
   pivot.scale = K; pivot.rotation = Yaw
   pivot.position = BottomCenter - rotateYaw(localBottom*K)          // scaled about the bounds-bottom centre: stands on the same spot
```

### Animation (`Tick`, `cpp:4407-4480`, dt = min(video dt, 0.1))
```
Step 0: Timer -= dt; if Timer<=0 && pool not empty:
          soft body off (restore materials, EnableSoftBody=false so the deformation is zeroed, tick off); Step=1; PhaseAge=0
          // while off, TickJiggle's random AddWobble skips it (it checks EnableSoftBody)
Step 1 (shrink, 0.35 s): u = clamp(PhaseAge/0.35,0,1); applyPose((1-u)^2*(1+0.8u))
          // this curve falls monotonically 1 -> 0 (no actual swell, despite the C++ comment)
          if u>=1: choices = pool - {current} - (bUniqueModels ? meshes now in the scene except this shifter : {})
                   if choices: applyMesh(choices[R.randInt(0, len-1)])
                   Step=2; PhaseAge=0        // ALWAYS: with no free choice it pops back up as the same model
Step 2 (grow, 0.7 s): u = clamp(PhaseAge/0.7,0,1); applyPose(1 - exp(-6u)*cos(4.5*PI*u))
          // 0 -> overshoot 1.29 at u≈0.19 -> 0.92 (u≈0.42) -> 1.02 (u≈0.64) -> 0.995 (u≈0.86) -> 1 ("ぽよん")
          if u>=1: applyPose(1); setupWobble(); SB.AddWobble(1); Step=0; Timer=Interval
```
A full cycle is 5 + 0.35 + 0.7 = **6.05 s** of video time.

"Meshes now in the scene" (`GatherSceneMeshes`, `cpp:4517-4569`) means:
- every visible StaticMeshActor's mesh (the originals, the grass and the globe included);
- every active rain item's model;
- bodies still popping;
- the other shifters' current meshes.

### Wobble (`SetupWobble`, `cpp:4308-4344`)
- The preset comes from the **new** mesh name, without balancing, plus the tune (Speed/Duration).
- `TimeScale = MotionTimeScale`, `Intensity = 0.9*Strength` (level: Jelly 0.36, Balloon 0.3, Rubber 0.9), a new phase seed per change from the shifter's own stream `R`, and `EnableSoftBody = true` again. The soft body is re-set-up (state reset), then `AddWobble(1)` gives the landing "ぷるん" after the grow.
- Random extra wobbles come from TickJiggle (§1.6).

### Interactions
- The shifter is a **fixed disc** of radius `0.35*TargetLongest` (Copepod 27.9, Pluteus 51.5, Crab 31.2 cm) at BottomCenter:
  - in contacts, items that touch it are knocked "pon" and it does not move (`cpp:4671-4677`);
  - in the camera-space "room" picking (`:4810-4815`);
  - in the originals' wander paths (`:4990-4995`).
- It is not in `ObstacleCircles` (only the globe and WalkObstacles are, `:2482-2501`).
- It is never shaken by ShakeNear.
- Its current model counts toward unique models: rain does not pick a model a shifter is showing (`:3313`).
- `Finish` (RestartRain or EndPlay) shows the original again (`:4487-4499`).

### Web port
Nothing exists yet. `main.js:134-136` adds the three spots as soft obstacles, and the originals stay static in `scene.glb`.

To port:
- Hide those three nodes.
- Spawn a pivot group per spot with the bottom-centre math above. The GLB bounds give `bounds_origin`/`bounds_extent` per model in `export_info.json`, in UE cm.
- Lazy-load the 45 target GLBs, and only pick models that are already loaded.
- Add the disc to the contact and spacing logic.

---

## 3. Grass sway (草のなびき)

### Settings
| C++ | DisplayName | Default | Source |
|---|---|---|---|
| `bGrassSway` | (none) | true | `h:1374-1376` |
| `GrassWindYaw` | (none) 風の吹いていく向き | 20 degrees (UE world yaw) | `h:1378-1380` |
| `GrassSwayStrength` | 草の揺れ幅 | C++ default 0.3; **level 0.5** (settings_dump). Fraction of grass height. | `h:1066-1069` |
| `GrassSwayPeriod` | 草のひと揺れの秒数 | 2.6 s (clamp ≥ 0.2) | `h:1071-1073` |
| `FloorExcludes` | (none) | `Grass`, `RedWeed`, `StemLeafy` (substring of the mesh name) | `h:1346-1348` |

### Which objects
These are all StaticMeshActors (not hidden, not the globe) whose mesh name contains an exclude string (`cpp:2540-2546`), and only when `bGrassSway` is on. There is no floor-position test (two strips stand at z = 310, above the floor). In this level there are 21: 14 strips (13 × `len3` at 17.4 cm, 1 × `len5` at 15.4 cm), 5 clumps (17.3 cm), `SM_Ngt_RedWeed` (32.7 cm) and `SM_StemLeafy_Mic` (51.6 cm). They are also never counted, removed, jiggled or dropped. RestartRain destroys their soft bodies and `CollectOriginals` attaches new ones (GrassTime restarts at 0).

### Setup (`AttachGrassSway`, `cpp:4176-4202`)
- A kinematic soft body is set up with the preset by name. All of them get **WaterBalloon**: WobbleFreq 4, WobbleDamping 5. There is no tune; Intensity 1; TimeScale 1.
- Per grass object:
  - `Base` = world bounds centre;
  - `Height` = 2·extentZ·|scaleZ| (the full height);
  - `Phase` = rand(0, 2PI).
  (`Height = max(1, …)`; the grass and floor-original PhaseSeeds and the grass phases come from `JiggleRandom`.)
- The culling bounds are widened to `clamp(1 + 1.5*Strength*Height/Across, current, 16)`, with `Across = max(1, min(extX·|sX|, extY·|sY|))` (half-extents). In three.js: set `frustumCulled = false`, or enlarge the bounding sphere.

### Wind each frame (`TickGrass`, `cpp:4204-4235`, video time)
```
GrassTime += dt
D    = (cos 20°, sin 20°, 0)    (UE XY; in GL: (D.x, 0, D.y))
Side = (-D.y, D.x, 0)
T    = GrassTime / max(0.2, GrassSwayPeriod)           // in "sways"
for each grass i (skip hidden / disabled):
  wave = 2PI*(T - dot(Base_i, D)/700)                  // a gust rolls across the floor: 700 cm per sway (≈269 cm/s)
  gust = 0.75 + 0.25*sin(2PI*0.37*T + 1.3)
  lean = gust*(0.2 + 0.8*sin(wave)) + 0.12*sin(2PI*2.3*T + Phase_i)   // -0.72..1.12, more downwind than upwind
  amp  = GrassSwayStrength * Height_i                  // level 0.5: 0.5*17.4 = 8.7 cm, RedWeed 16.4 cm, stem 25.8 cm
  WindOffset_i = D*(amp*lean) + Side*(amp*0.15*sin(2PI*1.7*T + 2*Phase_i))
  if the soft body is not ticking (dozing): SB.AddWobble(0.01)   // wake it; the wind keeps it awake afterwards
```
In video Hz: the main sway is 1/2.6 = 0.385 Hz, the gust 0.142 Hz, the flutter 0.885 Hz (±0.12), and the side wobble 0.654 Hz (±0.15).

### Making the shape follow the wind
`SwayQ` is not the WindOffset itself: it follows WindOffset through the sway spring (§1.7). With WaterBalloon values that spring has w = 0.45·2PI·4 = **11.31 rad/s** and envelope decay **3.0 /s**, stepped in sub-steps of ≤ 1/240 s with real dt (TimeScale 1). `|SwayQ|` is clamped to ≤ max(0.6·Radius, 1.3·|WindOffset|). The grass never rests, because WindOffset is never zero.

**Vertex bend** (HLSL `setup_soft_body.py:42-49`; every other term is about 0 for grass):
```
Hs = extentZ*|scaleZ|                          // HALF height (SwayHeight, SoftBody.cpp:944)
r  = vertexWS - meshCentreWS
h  = saturate(r.up/Hs*0.5 + 0.5)               // root 0, tip 1
off = SwayQ * h*h
off.up -= min(|SwayQ.xz|^2 * h^3 / (3*Hs), 1.2*Hs*h)   // the tip comes down as it leans
```
For three.js, compile once per grass material clone with `onBeforeCompile`. Pass uniforms `uSway` (vec3, m, GL axes), `uCentre` (vec3 world m) and `uHs` (m). Compute in world space:
```glsl
vec4 wp = modelMatrix * vec4(transformed, 1.0);
vec3 r = wp.xyz - uCentre;
float h = clamp(r.y / uHs * 0.5 + 0.5, 0.0, 1.0);
vec3 off = uSway * (h*h);
off.y -= min(dot(uSway.xz, uSway.xz) * h*h*h / (3.0*uHs), 1.2*uHs*h);
gl_Position = projectionMatrix * viewMatrix * vec4(wp.xyz + off, 1.0);
```
Normals are left unchanged, as in UE. Grass meshes may share materials with other nodes, so clone the material for each grass node, or batch by sharing one material and passing per-object values through `onBeforeRender`.

**Web port:** nothing yet. Grass is static in `scene.glb`. `main.js:119` only uses the excludes to keep grass out of the obstacles.

---

## 4. Globe spin (地球の自転)

| C++ | DisplayName | Default / level | Source |
|---|---|---|---|
| `Globe` | (none) | SM_EarthRound_Mic (StaticMeshActor_9) at (310,170,290), scale 1.1, no rotation | `h:1157-1159`, `setup_poster_rain.py:42` |
| `GlobeDegreesPerSecond` | 地球の回る速さ（度/秒） | 8 (the level is 8.0 too: **45 s per turn**; 0 stops it, negative reverses it) | `h:1075-1077` |
| `GlobeSpinAxis` | (none) | (0,0,1) in the globe's own frame | `h:1161-1163` |
| `bSpinGlobeAroundBoundsCenter` | (none) | true | `h:1165-1167` |
| `bGlobeCollider` | (none) | true (an invisible sphere for Chaos bodies only) | `h:1294-1296` |

### Algorithm
At BeginPlay (`cpp:2203-2220`):
```
startT = globe transform
pivot  = actor bounds centre
axis   = startT.rotation * normalize(GlobeSpinAxis)   // world up here
angle  = 0
```
Each tick (`TickGlobe`, `cpp:5209-5221`, **video time**, not scaled by MotionTimeScale):
```
angle = fmod(angle + GlobeDegreesPerSecond*dt, 360)
Q = quat(axis, rad(angle))
location = pivot + Q*(startT.location - pivot)
rotation = Q*startT.rotation       // absolute from the start: no drift
```
`RestartRain` resets the angle and the transform (`cpp:3954-3958`).

A positive angle about UE +Z turns +X toward +Y. Because GL = (x, z, y), that is a **negative** `rotation.y` in three.js.

### Interactions
- The obstacle circle is the bounds centre with radius `max(ext.x, ext.y) + ObstaclePadding(15)` (`cpp:2482-2496`). A vertical-axis spin does not change it.
- Thrown rain avoids its bounds sphere (`cpp:3752-3758`).
- It is never a floor object (`cpp:2529`).

### Web port
Done (`main.js:126-132`, `:389`):
- the pivot group at the Box3 centre, `rotation.y -= 8°/s * dt` (video time, dt clamped to 0.05). The direction and speed match UE;
- the obstacle radius `max(size.x,size.z)*50 + padding` matches.

Small differences:
- the rotation is incremental rather than absolute (harmless);
- `config.js` has `globeDegreesPerSecond: 8`, the same as the level.

The project memory records a web-only change the user accepted: **the globe spins faster with scroll speed (「くるーっと」)**. That is not in UE: add a boost on top of the 8 °/s base, for example one that is proportional to the scroll velocity and eases back to the base.

---

## 5. Site-specific notes and suggestions for this area

1. **Every original now falls and walks** (new request). In UE the "元の物の揺らめき" trembling (AttachJiggle and the 0.7-1.8 s AddWobble timers, `OriginalJiggleIntensity` with the `Even` boost, ShakeNear within 300 cm) only exists for originals standing on the floor. Walking rain items get **no** idle tremble in UE (§1.6 note). If all originals become rain items, that living "ぷるぷる" disappears from the floor.
   - Suggestion: run the TickJiggle timer (AddWobble rand 0.35-0.75 every rand 0.7-1.8 s) and ShakeNear on every landed item, or at least on the ones that started as originals, using their soft Intensity. Note the size gap in the level: a floor original's Intensity is `0.3×Even×Strength` (Jelly/Balloon 0.12-0.24, Rubber 0.9-1.8), a walker's only 0.045-0.135; an ex-original turned walker would tremble far less unless it keeps its original Intensity.
2. **Shape-shifters vs. "ground objects also fall"**. UE keeps the three shifter spots standing and shifting; they are never dropped. The memory says shape-shift stays "as in UE". The new request says ground objects fall at start. **Decide**: keep the shifters fixed (UE behaviour; recommended), or let them drop in once at start and then begin shifting at their landing spot. They must stay out of walking either way.
3. **Bounce look.** UE's poster bouncers are Chaos bodies with soft Intensity `FallingWobble×Strength` (level 0.12 / 0.1 / 0.3 for Jelly / Balloon / Rubber), so their splat and boing is about 2.2× stronger than a walker's `0.45×FallingWobble×Strength` (level 0.054 / 0.045 / 0.135), but they get no hand-made squash. The web uses the hand-made bounce. Suggestion: while `state` is Falling or Bouncing for `motion==='bounce'`, drive the soft body with `FallingWobble*Strength` and AddImpact on every floor hit. Switch to `0.45*FallingWobble*Strength` at EnterWaking. This is closer to the video than UE's own fallback, which uses 0.45× throughout (and keeps the hand-made squash).
4. **Cost.** The soft body is per-object uniforms only: 3 vec4 matrix rows plus about 6 floats. Clone the material per item (the program is shared) with `onBeforeCompile` and a `customProgramCacheKey`. On phones, use UE's scale-only fallback (§1.7), or skip the ripple and breath terms. Let soft bodies sleep with the same Energy < 0.003 rule so idle items cost nothing.
5. **Time scale.** The soft springs of items and originals must use the site's motion scale: 1/2 if the user's accepted web change is applied, though `config.js` still says 1/3. The grass, the globe, the shifter timers and the 揺らめき timers stay in video time.
6. **Accessibility.** Consider `prefers-reduced-motion`: lower the grass amplitude, globe speed and wobble strengths. This is new and not in UE, so ask before adding it.
7. **Placeholders.** The site copy is 「タイトル」 / 「仮の文章です。」×n per the request; it does not affect this area.

---

## Verification notes

Checked claim by claim against `PosterRain.h/.cpp`, `SoftBody.h/.cpp`, `setup_soft_body.py` (HLSL), `Web/tools/settings_dump.json`, `scene_dump.json`, `Web/assets/export_info.json` and `Web/js/*`. Corrected:

1. **Level values.** `settings_dump.json` does exist. The level overrides C++ defaults that this spec had assumed: `FallingWobble 0.3` (not 1), `OriginalJiggleIntensity 0.3` (not 1), `WaterBalloonPerJelly 3.0` (not 0.25), `JellyTune.Strength 0.4` (not 1), `GrassSwayStrength 0.5` (not 0.3). A table was added under Sources. §1.1, §1.2, §1.4, §1.5, §1.6, §1.7 (typical sizes), §1.9, §2 wobble, §3 and §5 now give the level numbers.
2. **Balancing pattern.** With the level's 3.0 the deal is Jelly, Balloon, Balloon, Balloon (not 4 jellies : 1 balloon). Added: `bOverrideSoftPreset` skips balancing, and the order in which the counters advance at start.
3. **Intensity table (§1.4).** Recomputed for the level: walkers 0.054 / 0.045 / 0.135, physics bodies 0.12 / 0.1 / 0.3, originals 0.12 / 0.12 / 0.9 ×sizeF, shifters 0.36 / 0.3 / 0.9. `Size` has a `max(1, …)`. No item soft body at all when the intensity is 0.
4. **Knock / Poke (§1.5).** On a physics body they only call `body.SB.AddWobble` (no hand-made jiggle). Knock checks bHold first. Poke strength already includes FallingWobble, and the SB Intensity includes it again.
5. **Jiggle timer start (§1.6).** It is `rand(0, max(0.1, Interval.Y))`, not `Hi`. `IsIdle()` for a physics body is "its soft body is resting". ShakeNear measures from the original's actor location. All the timers share the `JiggleRandom` stream.
6. **Time bases.** Item time uses `min(dt, 0.25)×TimeScale`, and TimeScale is clamped to 0.01-10. The manager timers use unclamped dt, and the shifter uses `min(dt, 0.1)`. Added the manager tick order.
7. **Soft-body rest (§1.7).** A physics body's still test is `!awake || speedN < 4`. A rested kinematic body dozes and ticks every 0.25 s. `PrevVelocity` stores the raw velocity. ProcessImpact is skipped while disabled.
8. **Typical sizes (§1.7).** Air stretch max = StretchStrength×Intensity (30 %, not 28 %). Added the level-value sizes (about 1 % squash for a Jelly walker).
9. **Shape-shifter step 1 (§2).** Step=2 is set **always**, even with no free choice (it regrows as the same model). Fixed the grow-curve extremes: 1.29 at u≈0.19, 0.92 at u≈0.42, 1.02 at u≈0.64, 0.995 at u≈0.86. Candidates must also match `OriginalNamePrefixes` and must not be WalkObstacles. Added the soft-body re-enable / re-setup in SetupWobble and the TickJiggle skip while it is disabled.
10. **Grass (§3).** There are 14 strips (13 × len3 at 17.4 cm, 1 × len5 at 15.4 cm), not 13. The lean range is -0.72..1.12 (not -0.42). Amplitude examples now use the level 0.5. Added the `clamp(…, current, 16)` and `Across` definition for the bounds, the AddWobble(0.01) wake, the `bGrassSway`/hidden/globe conditions, and the RestartRain re-attach.
11. **Suggestions (§5).** Updated the numbers in suggestion 3 and added the original-vs-walker intensity gap to suggestion 1.

Confirmed unchanged:
- the preset table and physics fields;
- PosterApplySoftTune;
- the jiggle and wobble formulas and constants;
- every cited trigger;
- ProcessImpact, AddWobble, StepSprings and the Tick inertia and stretch;
- WriteDeformation and the HLSL, including the grass droop and the scale fallback;
- the shifter bottom-centre math, the TargetLongest and disc radii (79.7 / 147.2 / 89.0 → 27.9 / 51.5 / 31.2 cm), the timer offsets, the shrink curve (monotonic) and GatherSceneMeshes;
- the grass wind formula and frequencies, and the sway spring (11.31 rad/s, 3.0 /s);
- the globe algorithm and its web direction;
- the web-port line references.
