# Port spec: originals on the floor (walking, tumbling, trembling, bumping, open-space seeking)

Source: `Source/MyProject4/PosterRain.h` / `PosterRain.cpp` (UE 5.6), plus `SoftBody.h/.cpp` for the trembling.
Line numbers below are for the files as of 2026-12-07. All units: cm, seconds, degrees, UE axes (X fwd, Y right, Z up)
unless stated. Web mapping (already used by the port): `toGL(x,y,z) = (x, z, y) / 100`.

> Relevance to the current user request. The user now wants every original near the floor to fall at page start and
> then walk like the rain. If the web version does that, no originals stay put, and the `Pushed` system (sections 2-6)
> has nothing to drive. In that case only these parts still matter: section 7 (seek open space), which walking items
> share; the non-overlap tools (section 3.3 goal checks, `Blocked`, section 5 contacts), which can be reused for items;
> and section 4 (trembling), which idle landed items also use. The orchestrator must decide this. The spec below
> describes the UE behaviour in full either way.
> Note: in UE with the real BP settings, every floor original is replaceable. They are claimed and popped one by one as the
> rain lands (section 1.1), so even in UE they are gone after the first ~18 landings. The trembling strength for originals
> is `OriginalJiggleIntensity = 0.3`. For idle items it is `FallingWobble = 0.3`.

---

## 1. Which objects are "floor originals" and the data each one keeps

### 1.1 Selection (`CollectOriginals`, PosterRain.cpp:2503-2633)
These steps run for every `AStaticMeshActor` in the level, using the **static mesh asset name** (`Name = Mesh->GetName()`, :2539):
1. Skip it if it is invalid, the globe, or hidden (:2529).
2. If `IsFloorExcluded(Name)` (name contains "Grass", "RedWeed" or "StemLeafy"), it becomes grass sway and is skipped (:2540-2547).
3. Skip it if it is in `WalkObstacles` (:2548), or if its name does not start with one of `OriginalNamePrefixes`
   (`SM_Mic_`, `SM_Dia_`, `SM_Ngt_`, `SM_GeidaiKun_`, PosterRain.h:1334) (:2552).
4. Bounds come from the mesh asset (local `MB.Origin`, `MB.BoxExtent`) transformed by the component:
   `Center = T.TransformPosition(MB.Origin)`, `Bottom = Center.Z - MB.BoxExtent.Z * |Scale.Z|` (rotation ignored) (:2556-2559).
5. `bFloating = Bottom > GroundZ + FloatingMinHeight` (30, h:1356). A floater also counts when it lies outside the
   floor but within `FloatingEdgeMargin` (120) of its edge and can be seen by the camera (:2561-2564). This edge case
   needs `bDropFloatingOriginals` (true) and uses `IsInsideWalkArea(Ground, -FloatingEdgeMargin)` with `Ground = (Center.xy, GroundZ)`.
   `IsVisibleFromCamera(Center)` (cpp:3206) projects into the fixed camera: `L.x >= 10`, `|L.y/(L.x*TanH)| <= Limit` and
   `|L.z/(L.x*TanV)| <= Limit`, where `Limit = max(0.05, 1 - 2*CameraViewMargin)` = 0.84 (CameraViewMargin 0.08, h:1308).
   It returns true when there is no camera view. `DropFloatingOriginal` (cpp:4053) later pulls such an edge floater's
   drop point inside the floor.
6. Skip anything more than 50 cm below the floor, unless `bHasCameraView` is set and the camera can see it, and anything
   not over the walk area unless it is an edge floater from step 5 (:2567-2572).
7. Shape-shift meshes (`ShapeShiftMeshNames`) become shape-shifters, one per name. They are **not** in `Pushed` (:2573-2578).
8. The rest goes to `OnFloor` or `Floating`. `Floating` objects are dropped as rain items (another spec), are hidden, and are never in `Pushed`.
9. `OnFloor` is sorted by actor name and then shuffled with the seeded `Random` (:2581-2587).

For each `OnFloor` original (:2590-2633):
- If it is replaceable, add `Spots[actor] = (Center.X, Center.Y, GroundZ)`. Replaceable originals also join `DefaultSpots` and, when `bKeepFloorCount` is on, `OriginalQueue`.
  `IsReplaceable` (cpp:4501) is false for everything when `bReplaceOriginalObjects` is off (the C++ default, h:1035).
  Otherwise it returns the actor's `OriginalSwitches[].bReplace` entry, or true if the actor is not in that list.
  **The BP has `bReplaceOriginalObjects = true`, and all 18 switches are on** (settings_dump.json). So every floor original
  is in `Spots`, `DefaultSpots` and `OriginalQueue`, and `FloorTarget = 18 + number of dropped floaters`. Because
  `bAimAtVanishingSpots` is true, each new rain item aims at the oldest unclaimed entry (`PickAimSpot`, originals first)
  and makes a `Claims` entry for it. `EnforceGroundLimit` (cpp:3815) then pops originals one by one with `RemoveOriginal`
  whenever `OriginalQueue + LandedQueue > FloorTarget`. In UE, therefore, the floor originals do not stay for good. They
  are replaced in order over the first rain, and while one is claimed it is "Awaited" (section 3.2).
- When `bJiggleFloorOriginals` is on (true, h:1364), call `AttachJiggle` (section 4). This applies to **every** floor original, replaceable or not.
- If the root's Mobility is Movable (true for every original in this map), create an `FPosterPushedOriginal` and append it to `Pushed`.

From `Web/tools/scene_dump.json` (bottom computed roughly, ignoring tilt), the floor originals that get a `Pushed`
entry are: Dia_Actinoptychus, Dia_BacillariaStack, Dia_NeedleLong, Dia_FlowerDiatom (sunken but visible),
Mic_Acantharian, Mic_AmphipodCurled, Mic_CombJelly, Mic_JellyBellBlue, Mic_JellyLantern, Mic_JellyPinkCap,
Mic_MysidGold, Mic_PinkHaloJelly, Mic_RedAnemoneCell, Mic_Siphonophore, Mic_Trochophore, Mic_Vorticella,
Ngt_BlueShark and Ngt_OrangeBear (exactly 18; this matches the BP's `OriginalSwitches` list in settings_dump.json). Mic_Pluteus, Ngt_GreenSpiderCrab and Mic_CopepodBlue are shape-shifters. The rest are floaters.

### 1.2 `FPosterPushedOriginal` (PosterRain.h:821-848) and its initial values (cpp:2614-2631)
`Ext = MeshAsset.Bounds.BoxExtent * |ComponentScale|` is the scaled extent in **mesh-local axes** (not rotated).

| field | meaning | initial value |
|---|---|---|
| `Actor` | the original | - |
| `Home` (FTransform) | the root's world transform at start | `Root->GetComponentTransform()` |
| `HomeXY` | footprint centre = mesh bounds centre XY | `(Center.X, Center.Y)` (not the root position) |
| `Offset` (2D) | push displacement (decays back to 0) | 0 |
| `Vel` (2D) | push velocity | 0 |
| `Lift`, `LiftVel` | push hop height and velocity | 0 |
| `Radius` | footprint radius | `max(5, 0.45*(Ext.X+Ext.Y))` |
| `HomeRot` | root world quaternion at start | `Root->GetComponentQuat()` |
| `Wander` (2D) | current wander offset from home | 0 |
| `WanderGoal` (2D) | target wander offset (relative to `HomeXY`) | 0 |
| `WanderWait` | pause left, **video seconds** | `JiggleRandom.FRandRange(0.2, 3)` |
| `StepPhase` | gait phase, radians | `FRandRange(0, 2π)` |
| `Moving` | 0..1 eased "is walking" | 0 |
| `CenterOffset` (3D) | mesh bounds centre minus root location (world) | `CompT.TransformPosition(MB.Origin) - Home.Location` |
| `BoxRot` | component world quaternion | `Comp->GetComponentQuat()` |
| `BoxExtent` | `Ext` | |
| `TumbleYaw`, `TumbleClock`, `TumbleOn` | tumble state | 0 |
| `TumbleSeed` | noise seed | `FRandRange(0, 1000)` |
| `TumbleDir` | spin direction times speed variety | `(FRand()<0.5 ? -1 : 1) * FRandRange(0.8, 1.25)` |
| `RollVec` (2D) | eased waddle, axis times angle (radians) | 0 |

`JiggleRandom` is a seeded stream (`bUseFixedSeed ? RandomSeed*7+3 : Rand()`, cpp:2224/3953). On the web, `Math.random` is fine.

**Derived position used everywhere:** `posXY = HomeXY + Wander + Offset`, the "where it stands now".

---

## 2. Settings (UPROPERTY, defaults from C++)

The BP instance overrides some of these values. `Web/tools/settings_dump.json` (written 2026-12-07 11:18) has the
real values in `manager`. **Use the BP column.** It differs from the C++ default in these rows: OriginalJiggleIntensity
**0.3**, WaterBalloonPerJelly **3.0**, JellyTune.Strength **0.4**, plus `FallingWobble` **0.3** (C++ 1, h:993),
`bReplaceOriginalObjects` **true** (C++ false, h:1035), `bUseFixedSeed` true / `RandomSeed` 42 and `CameraViewMargin` 0.08.
Every other row below matches its C++ default. `WalkObstacles` is empty, so `ObstacleCircles` holds only the globe.

| C++ name | DisplayName (JP) | default (C++ -> **BP**) | h line | clock |
|---|---|---|---|---|
| `MotionTimeScale` | 動きの速さ | 1 (scene: **0.333**) | 920 | - |
| `bOriginalsWander` | 元の物もうろうろする | true | 948 | - |
| `OriginalWanderRadius` | 元の物がうろうろする範囲（cm） | 80 (ClampMin 5) | 952 | - |
| `OriginalWanderSpeed` | 元の物の歩く速さ | 35 cm/s (ClampMin 1) | 956 | **item time** (slowed by Ts) |
| `OriginalWanderPause` | 元の物が立ち止まる時間（秒） | (1, 4) | 960 | **video time** |
| `bSeekOpenSpace` | カメラから見て空いている方へ歩く | true | 964 | - |
| `SeekOpenSpaceStrength` | 空いている方を選ぶ強さ | 0.7 (0..1) | 968 | - |
| `bSpinOriginals` | 回転：元から置いてある物 | true | 980 | - |
| `SpinSecondsPerTurn` | 回転 1 周の秒数 | 30 (3..600) | 984 | **video time** |
| `SpinTiltDegrees` | 回転のゆらゆら傾き（度） | 15 (0..45) | 988 | - |
| `OriginalJiggleIntensity` | 元の物の揺らめき | 1 -> **0.3** (0..3) | 997 | - |
| `OriginalJiggleInterval` | 揺らめきの間隔（秒） | (0.7, 1.8) | 1001 | **video time** (raw DeltaSeconds) |
| `WaterBalloonPerJelly` | 水風船タイプの数（ゼリー1に対して） | 0.25 -> **3.0** | 1005 | - |
| `JellyTune` / `WaterBalloonTune` / `RubberTune` | ゼリー／水風船／ゴムの揺れ方 | Strength 1, 1/3, 1 -> **0.4, 1/3, 1**; Speed 1; Duration 1 | 1009-1017 | - |
| `bBounceOnContact` | ぶつかったら跳ね返る | true | 1022 | - |
| `BounceOnContactSpeed` | 跳ね返る強さ | 160 cm/s (0..1000) | 1026 | item time |
| `OriginalReturnSeconds` | 元の物が戻るまでの秒数 | 3 (ClampMin 0.3) | 1030 | **video time** (see 5.3) |
| `ObstaclePadding` | (障害物のまわりの余白) | 15 | 1329 | - |
| `bJiggleFloorOriginals` | (床の上の最初からある物をぷるぷる震わせる) | true | 1364 | - |
| `LandingShakeRadius` | (近くに物が着地したとき震える範囲) | 300 | 1368 | - |
| `SoftPresetRules` | (名前ごとの柔らかさ) | Mic->Jelly, Dia->Rubber, Ngt->WaterBalloon (cpp:2177) | 1268 | - |
| `DefaultSoftPreset` | | WaterBalloon | 1272 | - |

Clock conventions: `Ts = max(0.05, MotionTimeScale)`. In `TickPushedOriginals`, `Dt = min(DeltaSeconds, 0.1) * Ts` is
**item time** and `Dt/Ts` is **video time**. In the web, `itemDt = dt * C.timeScale` (main.js) is the same idea, with
`dt` clamped to 0.05 rather than 0.1.

Manager tick order (cpp:5223-5235): `TickGlobe -> TickJiggle -> TickGrass -> (drop dead ActiveItems) -> TickIdleItems ->
TickContacts -> TickPushedOriginals -> EnforceGroundLimit`. Items tick as their own actors.

---

## 3. Wandering about home (`TickPushedOriginals`, cpp:5025-5143; goal pick cpp:4955-5023)

### 3.1 Per-frame preamble (cpp:5027-5041)
```
Ts = max(0.05, MotionTimeScale)
Awaited = PurgeClaims()                 // set of actors something is currently falling onto (cpp:3433)
Landings = GatherPendingLandings(except = null)
Dt = min(DeltaSeconds, 0.1) * Ts        // item time
Speed = max(1, OriginalWanderSpeed)
PauseLo = max(0, min(Pause.X, Pause.Y)); PauseHi = max(PauseLo, max(Pause.X, Pause.Y))
```

### 3.2 Per original `i` (cpp:5042-5138)
```
A = P.Actor
bBumped = !(|Vel.x|<=5 && |Vel.y|<=5) || P.Lift > 0          // FVector2D::IsNearlyZero(5) is per component
WantMoving = 0
if (!bOriginalsWander) P.WanderGoal = (0,0)                  // walk home and stay
if (A valid && !hidden && A not in Awaited && !bBumped):
    To = WanderGoal - Wander; Dist = |To|
    // stop before a landing (cpp:5056-5068)
    if (bOriginalsWander && Dist > 1):
        Goal = HomeXY + WanderGoal
        for L in Landings:
            if PathHits(HomeXY + Wander, Goal, L.xy, P.Radius + L.z):
                WanderGoal = Wander; WanderWait = rand(PauseLo, PauseHi); break
    To2 = WanderGoal - Wander; Dist2 = |To2|
    if (Dist2 > 1):
        Step = min(Dist2, Speed * (0.35 + 0.65*Moving) * Dt)       // eased start; no easing on arrival
        Dir = To2 / Dist2
        Cur = HomeXY + Wander + Offset
        if (!Blocked(Cur + Dir*Step)):        Wander += Dir*Step; WantMoving = 1
        else if (bOriginalsWander):          WanderGoal = Wander; WanderWait = rand(PauseLo, PauseHi)
        else:                                 // going home with someone in the way: side-step (left)
            Side = (-Dir.y, Dir.x)
            if (!Blocked(Cur + Side*Step)):   Wander += Side*Step; WantMoving = 1
    else if (bOriginalsWander):
        WanderWait -= Dt / Ts                 // video seconds
        if (WanderWait <= 0):
            WanderGoal = PickOriginalWanderGoal(P, i)
            WanderWait = rand(PauseLo, PauseHi)   // already set for the NEXT stop
Moving = FInterpTo(Moving, WantMoving, Dt, 4)            // item time
StepPhase += Dt * 2π * 1.6 * Moving                      // 1.6 steps/item-second
// tumble clock: section 6.1
```
Notes:
- An **Awaited** original freezes in place: it does not walk and its pause timer does not count down. With the BP settings
  this really happens, because every floor original is replaceable (section 1.1). `PurgeClaims` (cpp:3433) keeps a claim only
  while its item is valid, not removing and not yet in `LandedQueue`, and its victim is valid and visible. `Moving` eases
  to 0. While it is claimed, `PickAimSpot` aims the falling item at `HomeXY + Wander` (not `+ Offset`) and
  rewrites `Spots[A]` to that point (cpp:3623-3628).
- `Blocked(Next)` (cpp:5078-5095) checks **only other Pushed originals** (it skips itself and any invalid or hidden one):
  `OC = O.HomeXY + O.Wander + O.Offset`, `Need = P.Radius + O.Radius + 5`. It returns true when
  `dist²(Next, OC) < Need²` **and** `dist²(Next, OC) < dist²(Cur, OC)`. Moving away from a neighbour that already
  overlaps is always allowed. Items, obstacles and shape-shifters are not checked here; the goal picker avoids them
  (3.3), and items avoid originals on their own.
- Originals never turn to face their walking direction. Their only rotations are the tumble and the waddle roll (section 6).

`FInterpTo(cur, tgt, dt, speed)`: if `speed <= 0` return tgt; `d = tgt - cur`; if `d² < 1e-8` return tgt;
return `cur + d * clamp(dt*speed, 0, 1)`.

### 3.3 `PickOriginalWanderGoal(P, Self)` (cpp:4955-5023)
```
R = max(5, OriginalWanderRadius)
From = HomeXY + Wander                        // note: Offset not included
Landings = GatherPendingLandings(except = P.Actor)
FreeGoals = [], FreePoints = []
for Try in 0..13 while FreeGoals.length < 5:
    G = clampToMaxSize((rand(-1,1), rand(-1,1)), 1) * R   // square sample clamped onto the unit disc: ~21% land on the rim
    W = HomeXY + G                                         // around HOME, not around the current spot
    if !IsInsideWalkArea(W, inset = P.Radius): continue
    free = true
    for each ObstacleCircle O (globe + WalkObstacles; O.z = radius):  free &= !PathHits(From, W, O.xy, O.z + P.Radius)
    for each other Pushed O (j != Self, valid, not hidden):
        Need = P.Radius + O.Radius + 10
        free &= !PathHits(From, W, O.HomeXY+O.Wander+O.Offset, Need) && dist²(W, O.HomeXY+O.WanderGoal) > Need²
    for each ShapeShifter S:  free &= !PathHits(From, W, S.footXY, P.Radius + S.FootRadius + 10)   // FootRadius = 0.35*TargetLongest (h:761)
    for each landed, non-removing item I:   // END POINT ONLY, not the path
        Need = P.Radius + 0.85*I.FootRadius + 10;  free &= dist²(W, I.footXY) > Need²
    for each L in Landings:   free &= !PathHits(From, W, L.xy, P.Radius + L.z)
    if free: FreeGoals.push(G); FreePoints.push(W)
if FreeGoals nonempty: return FreeGoals[ PickRoomiest(FreePoints, P.Radius, P.Actor) ]   // section 7; index 0 = plain random choice
return P.Wander                                                // nowhere free: stay this time
```
The return value is an offset relative to `HomeXY`. Each check short-circuits once `free` turns false.

`IsInsideWalkArea(p, inset)` (cpp:3198): p is taken into the walk-area box's local frame (rotation and location only, no scale).
It returns `|lx| <= E.x - inset && |ly| <= E.y - inset`. Web: walkArea `{x:290, y:-160, yaw:37, ex:440, ey:440}`, already in config.js.

`ObstacleCircles` (RefreshObstacles, cpp:2482-2501): `(Origin.xy, max(Extent.x, Extent.y) + ObstaclePadding)` for
the globe and each `WalkObstacles` entry. They use `GetActorBounds(false, Origin, Extent, true)`, which takes the world AABB
of **all** components, not only the colliding ones, and includes child actors. `WalkObstacles` is empty in the BP. The web's
`world.obstacles` entries with `hard:true` are the same thing for the globe.

### 3.4 Geometry helpers (anonymous namespace, cpp:4932-4952)
```
SegDistSq2D(A, B, C):  AB = B-A; L = |AB|²; t = L > 1e-4 ? clamp(dot(C-A, AB)/L, 0, 1) : 0; return dist²(A + AB*t, C)
PathHits(A, B, C, Need):
    if SegDistSq2D(A,B,C) >= Need²: return false
    startInside = dist²(A, C) < Need²
    return !(startInside && dot(B-A, C-A) <= 0)        // already inside and heading away: allowed
```

### 3.5 `GatherPendingLandings(Out, Except)` (cpp:4906-4930)
- Every `Spots` entry whose key is an item that is valid, not removing and **not landed** adds
  `(spot.x, spot.y, z = item.FootRadius + 30)`. This is where things still in the air will come down.
- Every `Claims` entry (item -> victim) where the item is valid and not removing, the victim is valid and
  `victim != Except`, and the victim has a `Spots` entry, adds `(victimSpot.xy, item.FootRadius + 30)`.
- `z` is used as a radius.

---

## 4. Trembling (元の物の揺らめき) — `AttachJiggle` cpp:4029-4051, `TickJiggle` cpp:4237-4263, `ShakeNear` cpp:4265-4280

### 4.1 Setup per floor original
```
Preset = BalanceSoftPreset( first SoftPresetRules prefix match on the mesh name, else DefaultSoftPreset )
         // BalanceSoftPreset (cpp:3988): Jelly/WaterBalloon are re-shared so balloon:jelly = WaterBalloonPerJelly:1
         //   R = max(0, WaterBalloonPerJelly); share = R/(1+R); N = jelly+balloon+1;
         //   if floor(share*N + 1e-3) > balloonCount -> WaterBalloon (balloon++) else Jelly (jelly++). Rubber etc. unchanged.
         // The counters are reset in CollectOriginals and SHARED with rain items (SpawnItem, cpp:3724), so the floor
         // originals (in their shuffled order, Mic_ and Ngt_ alike) take the first draws. With the BP's R = 3 the
         // sequence is J B B B J B B B ... (3 of 4 become WaterBalloon). Dia_ stay Rubber.
SoftBody: Kinematic, ApplyPreset(Preset), then PosterApplySoftTune(Speed, Duration) of that preset's tune (no-op at 1,1)
Size = max(1, max component of Ext)
Even = clamp(0.12 / max(0.02, WobbleAmplitude), 1, 3) * clamp(25 / Size, 1, 2)
Intensity = OriginalJiggleIntensity * Even * max(0, Tune.Strength)  // BP: 0.3 * Even * (Jelly 0.4 | Balloon 1/3 | Rubber 1)
                                                                    // e.g. Rubber small: 0.3*3*2*1 = 1.8; Jelly large: 0.3*1*1*0.4 = 0.12
SB.TimeScale = MotionTimeScale
SB.PhaseSeed = JiggleRandom.RandRange(1, MAX_int32-1)               // ripple phase only
timer = rand(0, max(0.1, OriginalJiggleInterval.Y))                 // first tremble soon, staggered
```
Preset wobble parameters (SoftBody.cpp:66-101):
- Jelly: A 0.12, f 5 Hz, damping 1.6.
- Rubber: A 0.04, f 6, damping 8.
- WaterBalloon (the defaults): A 0.1, f 4, damping 5 (SoftBody.h:89-91).

### 4.2 Tick (video time, **not** scaled by Ts)
```
Lo = max(0.05, min(Interval.X, Interval.Y)); Hi = max(Lo, max(Interval.X, Interval.Y))
for each jiggle comp (skip if owner hidden / disabled):
    timer -= DeltaSeconds
    if timer <= 0: AddWobble(rand(0.35, 0.75)); timer = rand(Lo, Hi)
```
("Disabled" means `!SB->EnableSoftBody`. Removed originals take their timer out of the list too: `RemoveOriginal` removes the comp and its timer.)
Shape-shifters instead tremble at random with probability `DeltaSeconds / max(0.1, 0.5*(Lo+Hi))` per frame (cpp:4255-4262).
Landed idle **items** reuse the same interval with `Poke(min(1, rand(0.35,0.75)*FallingWobble))` (`TickIdleItems`, cpp:4571-4603).
This covers only items that are landed, not removing and `IsIdle()`. The first timer is `rand(0, Hi)` and is created
lazily. The whole thing is skipped when `FallingWobble <= 0`. The BP has FallingWobble = **0.3**, so the poke strength is `0.105..0.225`.

### 4.3 Extra kicks
- When any item lands, `HandleLanding` (cpp:3801) calls `ShakeNear(item location, 1)`. Every trembling original within
  `LandingShakeRadius` (2D distance from the **actor location**) gets `AddWobble(1 * (1 - D/300))`.
- A bump (`PushOriginal`) calls `AddWobble(0.9)` (cpp:4619-4625).

### 4.4 What `AddWobble` does (SoftBody.cpp:577-584, 631-668)
```
s = clamp(Strength, 0, 1) * Intensity
BreathV += s * WobbleAmplitude * 2π*WobbleFrequency
RippleAmp = min(0.3, RippleAmp + s * WobbleAmplitude)
// each tick: dt = clamp(realDt, 1e-4, 0.1) * max(0.01, TimeScale); n = clamp(ceil(dt/(1/240)), 1, 64); h = dt/n
// n times (semi-implicit Euler, SoftBody.cpp:50-54, 656-657):
BreathV += (-(w²)*BreathQ - 2*D*BreathV) * h;  BreathQ += BreathV*h;  BreathQ = clamp(BreathQ, -0.3, 0.3)   // w = 2πf, D = WobbleDamping
// once per tick, after the sub-steps:
RippleAmp *= exp(-D*dt);  WaveTime += dt
```
Note that `D` is used directly as the `2*D*V` coefficient. It is not a damping ratio.
Side effect not covered above: the SoftBody is Kinematic, so it also reads the original's own movement (the velocity of
its visual centre). While an original walks or slides it gets (a) a small stretch along its travel direction:
`target = StretchStrength*Intensity*clamp(speedNormal/800, 0, 1)`, about 1% at 35 cm/s; and (b) an inertia sway (slosh) when
its acceleration changes. Both are tiny at the BP intensities, and the web can skip them.
In UE the material (MF_SoftBodyDeformation) turns `BreathQ` into a radial swell and `RippleAmp` into a surface wave
travelling at phase `2πf*WaveTime`. The C++ fallback for meshes without that material scales each local axis by `clamp(squash/stretch factor * (1 + BreathQ), 0.3, 2)`.
For a resting original this is effectively a uniform `(1 + BreathQ)` (SoftBody.cpp:904-918). **Web suggestion:** scale the original's mesh by `(1 + BreathQ)` about its
bounds centre. Add the ripple as an optional `onBeforeCompile` vertex wobble only if it is cheap enough on phones.
A full soft-body port is a separate spec.

---

## 5. Being bumped and coming back

### 5.1 Contact detection (`TickContacts`, cpp:4629-4753)
This runs only when `bBounceOnContact && BounceOnContactSpeed > 0`. Otherwise it clears `TouchingPairs` and `PairCooldown`.
Discs:
- Landed, non-removing items: `(footXY, 0.85*FootRadius)`. An item is skipped while `foot.Z > GroundZ + 4*FootRadius + 60`, high in a bounce.
- Every valid, visible Pushed original: `(HomeXY + Wander + Offset, Radius)`.
- Shape-shifters: `(footXY, FootRadius)`. They stand firm and are never pushed.

For each pair in which **at least one is an item** (original vs original or shape-shifter is skipped, cpp:4697):
```
D = B.C - A.C; Dist = |D|; Touch = A.R + B.R; Release = Touch + max(8, 0.25*Touch)
if Dist >= Release: continue
key = pair id
if key in TouchingPairs: Now.add(key); continue              // still touching from before: no new "pon"
if Dist >= Touch: continue
Now.add(key)
if PairCooldown[key] > now: continue                         // now = world time (video seconds)
PairCooldown[key] = now + max(1.5, OriginalReturnSeconds + 1)
N = Dist > 1 ? D/Dist : (cos a, sin a), a = rand(0, 2π)
hit(A, -N); hit(B, +N)
  item     -> Item.Knock(away, Speed, 1.1*Speed)              // items spec
  original -> PushOriginal(P, away, 0.8*Speed)                // Speed = BounceOnContactSpeed
TouchingPairs = Now
```
Expired cooldown entries are removed at the start of every tick.

### 5.2 `PushOriginal(P, Dir, Speed)` (cpp:4610-4627)
```
Vel += normalize(Dir) * Speed                    // 0.8*160 = 128 cm/s (item time)
LiftVel = max(LiftVel, 0.45*Speed)               // about 57.6 -> hop of about 1.7 cm
if bOriginalsWander: WanderGoal = Wander; WanderWait = rand(0.5, 1.5)   // stop; choose a new way later (video s)
SoftBody.AddWobble(0.9)
```

### 5.3 Slide, hop and return (cpp:5140-5174), item time, sub-stepped at h <= 1/120
```
ReturnRate = 3 / max(0.1, OriginalReturnSeconds * Ts)     // per item-second -> exp(-3) ≈ 5% left after ORS VIDEO seconds
Friction = 6
Left = min(DeltaSeconds, 0.1) * Ts
while Left > 1e-4:
  h = min(Left, 1/120); Left -= h
  for P in Pushed:
    if |Vel| comps <= 0.5 && |Offset| comps <= 0.05 && Lift <= 0 && LiftVel <= 0: Vel = Offset = 0; continue
    Offset += Vel*h
    Vel *= exp(-Friction*h)
    Settle = 1 - clamp(|Vel|/20, 0, 1)                    // only pulls home once it has nearly stopped sliding
    Offset *= exp(-ReturnRate*Settle*h)
    MaxOff = max(40, 3*Radius); if |Offset| > MaxOff: Offset = normalize(Offset)*MaxOff
    LiftVel -= 980*h; Lift += LiftVel*h; if Lift <= 0: Lift = LiftVel = 0
```
`Offset` sits on top of `Wander`, so the original returns to its current wander point, not to its original home.
While it is `bBumped` (section 3.2), it neither wanders nor counts down its pause.

---

## 6. Pose: slow tumble, waddle, hop (cpp:5130-5138 clock; 5176-5219 pose)

### 6.1 Tumble clock (inside the per-original loop, every frame, for all of them)
```
VDt = Dt / Ts                                   // video seconds
bSpin = bSpinOriginals && A valid && !hidden    // spins ALL the time, standing or walking (unlike items)
TumbleOn = FInterpConstantTo(TumbleOn, bSpin?1:0, VDt, 0.5)     // linear, 2 video s to full
TumbleClock += VDt * TumbleOn
TumbleYaw = fmod(TumbleYaw + TumbleDir * 360/max(1, SpinSecondsPerTurn) * VDt * TumbleOn, 360)
```
`FInterpConstantTo(cur, tgt, dt, speed)` moves by at most `speed*dt` and does not overshoot.

### 6.2 `TumbleRotation(YawDeg, Clock, TiltDeg, On, Seed)` (cpp:147-153)
```
P = TiltDeg*On*clamp(1.6*Perlin1D(Clock*0.21 + Seed), -1, 1)
R = TiltDeg*On*clamp(1.6*Perlin1D(Clock*0.17 + Seed + 37.7), -1, 1)
TQ = FRotator(P, 0, R).Quaternion() * FQuat(Up, rad(YawDeg))      // yaw first, then the world-frame tilt
```
The originals use `Seed = P.TumbleSeed` and `TiltDeg = max(0, SpinTiltDegrees)`.
`FRotator(P,0,R).Quaternion()` equals `q_pitch * q_roll`, where roll is about UE X by -R and pitch is about UE Y by -P.

**In three.js (GL axes):** UE `FQuat(axis a, θ)` maps to a GL quaternion about `(a.x, a.z, a.y)` by **-θ**, so
```
TQ_gl = Euler(R*deg, -YawDeg*deg, P*deg, 'ZXY')   // = Rz(P) * Rx(R) * Ry(-Yaw)
```
item.js currently builds the walker tumble with `'YXZ'`, which applies the yaw **last**. The tilt axis then turns with
the yaw instead of staying world-fixed as it does in UE. It is a small visual difference, but use `'ZXY'` for originals,
and the walker version should be fixed the same way.

### 6.3 Pose each frame (skipped for invalid or hidden actors)
```
Hop  = Moving * min(4, 0.12*Radius) * |sin(StepPhase)|
Heading = normalize(WanderGoal - Wander)          // (0,0) when arrived
Roll = Moving * rad(5) * sin(StepPhase)
RollVec = Vector2DInterpTo(RollVec, Heading*Roll, min(DeltaSeconds, 0.1), 12)   // VIDEO dt, speed 12
RollAngle = |RollVec|
FullQ = RollAngle < 1e-4 ? TQ : FQuat((RollVec.x, RollVec.y, 0)/RollAngle, RollAngle) * TQ
        // a rock about the HEADING axis (side-to-side waddle), applied after the tumble
FloorLift = max(0, BoxHalfZ(FullQ*BoxRot, BoxExtent) - BoxHalfZ(BoxRot, BoxExtent))
Pivot = CenterOffset - FullQ.rotate(CenterOffset)                  // turn about the mesh bounds centre
RootPos = Home.Location + Pivot + (Wander.x+Offset.x, Wander.y+Offset.y, Lift + Hop + FloorLift)
RootRot = FullQ * HomeRot                                          // world-frame rotation on top of the home rotation
```
`BoxHalfZ(Q, E) = |Q·(E.x,0,0)|.z + |Q·(0,E.y,0)|.z + |Q·(0,0,E.z)|.z` (cpp:156-161) is the half-height of the turned box.
FloorLift raises the original just enough that no corner sinks into the floor.
`Vector2DInterpTo` is the same as `FInterpTo` but per vector; it snaps when `|d|² < 1e-4`.
In GL, the roll quaternion is about `(RollVec.x, 0, RollVec.y)/RollAngle` by `-RollAngle`.
In GL, compute `BoxHalfZ` with the `.y` component (that is UE Z), using GL quaternions and the extent mapped `(E.x, E.z, E.y)`.

There is no forward lean and no squash for originals. The only gait cues are the hop, the waddle roll, the eased start speed and the trembling
(plus the tiny SoftBody travel stretch noted in 4.4).

### 6.4 Reset and removal
- `RemoveOriginal` (cpp:2784-2840) runs when the original is replaced (popped). It removes its jiggle comp, records `P.Home`
  as the transform to restore, and removes the `Pushed` entry.
- `ReleaseFloorEffects` (cpp:4113, called on restart and end) puts every Pushed root back to `Home` and empties `Pushed`, `TouchingPairs` and `PairCooldown`.

---

## 7. Seeking open space (shared with walking items)

### 7.1 Callers
- Originals: `PickOriginalWanderGoal` (section 3.3), with `SelfRadius = P.Radius`.
- Items: `PickTravelDest` (cpp:1045, up to 6 "Good" spots 150..350 cm away) and the walker turn choice (cpp:1163-1183:
  6 headings, the first being the plain random `TargetHeading` and the others `Heading + rand(-1.2,1.2)`; each is probed at
  `Look = clamp(0.6*WanderRadius, 30, 80)` cm ahead, and probes beyond `WanderRadius` from `WalkHome` are dropped, except k=0,
  but only when `bWalkPlanned`).
  These use `SelfRadius = HalfFoot` and are covered in the items spec.

### 7.2 `PickRoomiest(Candidates, SelfRadius, Self)` (cpp:4879-4904)
```
if N <= 1 || !bSeekOpenSpace || SeekOpenSpaceStrength <= 0 || rand() >= SeekOpenSpaceStrength: return 0   // plain random
best = argmax_k ScreenRoom(Candidates[k], SelfRadius, Self)     // strict '>', so ties keep the earlier one
invalidate occupant cache                                        // so the next chooser this frame sees the new goal
return best
```

### 7.3 `ScreenRoom(P, SelfRadius, Self)` (cpp:4824-4877)
This uses the FixedCamera's CineCamera (no camera returns 0).
```
TanH = tan(rad(clamp(HFOV, 1, 170)/2)); TanV = tan(rad(clamp(VFOV, 1, 170)/2))
Project(XY, R): L = camera-local of (XY.x, XY.y, GroundZ + R)    // X fwd, Y right, Z up; no scale
                if L.x < 10: invalid
                S = (L.y/L.x, L.z/L.x) / TanH                     // BOTH axes divided by TanH: same unit, round distances
                Rs = R / L.x / TanH
(Me, MeR, L) = Project(P, max(5, SelfRadius)); if invalid return -10
OutX = |L.y/L.x|/TanH - 0.9; OutY = |L.z/L.x|/TanV - 0.9
if OutX > 0 || OutY > 0: return -1 - max(OutX, OutY)            // off (or at the edge of) the picture
Room = 1                                                        // anything above 1 counts as "plenty"
for O in RoomOccupants (skip O.Owner == Self):
    if Project(O.XY, O.Radius) valid: Room = min(Room, |S - Me| - Rs - MeR)
return Room
```
**Web:** use the live three.js camera, so the result follows each visitor's screen shape. Compute
`v = toGL(x, y, GroundZ+R).applyMatrix4(camera.matrixWorldInverse)` (metres), then `L.x = -v.z*100`, `L.y = v.x*100`,
`L.z = v.y*100`. `TanV = tan(rad(camera.fov)/2)` and `TanH = TanV*camera.aspect`. main.js's `resize()` changes the fov and aspect per screen.

### 7.4 `GatherRoomOccupants()` (cpp:4755-4822), rebuilt at most once per frame
- Each valid, non-removing item: if landed, `(footXY, FootRadius)`; else if it has a `Spots` entry, `(spot.xy, FootRadius)`.
  In addition, when it is travelling, `(TravelDest, FootRadius)`. The owner is the item.
- Each valid, visible Pushed original: `(HomeXY+Wander+Offset, Radius)`, plus `(HomeXY+WanderGoal, Radius)` when the goal
  differs from `Wander` by more than 1 on either axis.
- Each valid, visible `Spots` actor that is not an item and not in Pushed (a non-movable original): `(spot.xy, max(5, 0.45*(E.x+E.y)))`,
  where `E` is the **actor's world AABB half-size from colliding components only** (`GetActorBounds(true)`), not the mesh-local extent.
  In this map every floor original is Movable and in Pushed, so this case is empty.
- Shape-shifters: `(footXY, FootRadius)`.
- Obstacle circles: `(O.xy, O.z)`, with no owner.

---

## 8. What the web port already does and what is missing

Already there:
- `main.js load()` registers each floor original (name prefix, not grass, `box.min.y < floor + 0.3 m`) as a **static** circle in
  `world.obstacles`: `{x, y, r: 0.45*(size.x+size.z)*50, hard:false}`, from the world AABB.
- Walking items steer around these circles (`item.js stepWalk`). `pushOut` ignores them (only `hard`, i.e. the globe).
- `C.timeScale = 1/3` (= MotionTimeScale), `C.walkArea`, `C.obstaclePadding`, `C.spinSecondsPerTurn` and `C.spinTiltDegrees`.
- `noise1` (Perlin-like), and the tumble maths for items (`tumbleOn/Clock/Yaw`, seed+211 / +248.7, `rotatedHalfHeight` = `BoxHalfZ`).

Missing or different:
1. Originals never move: there is no `Pushed` state, wander, goal picking, `Blocked`, landing avoidance or awaiting claims.
2. There is no tumble or waddle or hop for originals, and no pivot-about-centre or FloorLift.
3. There is no trembling (no SoftBody): no periodic wobble, no landing shake, no bump wobble.
4. There are no contacts at all: no bump or "pon" between items and originals or between items, no PushOriginal or return.
   main.js `separate()` is a web-only soft push between landed items that UE does not have.
5. There is no `PickRoomiest`, `ScreenRoom` or occupant list: walkers and originals choose purely at random.
6. There are no `Spots`, `Claims` or `GatherPendingLandings`: falling items do not reserve a landing spot that walkers avoid.
7. Selection differs. The web filters by node label and world-AABB bottom, and does not check the walk-area or camera-visibility rules.
   Shape-shift meshes (Pluteus, GreenSpiderCrab, CopepodBlue) are treated as ordinary obstacles. The radius uses the world AABB,
   while UE uses the mesh-local extent times scale.
8. The web clamps `dt` to 0.05 where UE uses 0.1 (harmless). Randomness is not seeded.
9. The item tumble Euler order (`'YXZ'`) differs from UE (section 6.2).

Implementation notes for three.js:
- The originals are direct children of the glTF scene root. Keep a reference to each node. Record `Home` (position and quaternion)
  and get `CenterOffset` from the node-local geometry bounding box centre (`node.localToWorld(c) - node.position`).
  `BoxRot` = node world quaternion; `BoxExtent` = local half-size times |scale|. Convert to UE cm (or keep everything in GL and map axes as described).
- Every frame, set `node.position` = `RootPos` and `node.quaternion` = `FullQ_gl * HomeRot_gl`. Put the trembling scale on a
  child group, or scale about the centre by adjusting the position.
- Make `world.obstacles` entries for originals dynamic, by reading `posXY` each frame, or replace them with the occupant list from section 7.4.

## 9. Suggestions for the site version (for the user to decide)
- **Screen-space room on each visitor's screen:** compute `ScreenRoom` with the live camera (phones in portrait see more floor
  above and below), keep the 0.9 edge margin, and **re-pick** goals when the window is resized.
- **Trembling cost:** a uniform `1+BreathQ` scale is nearly free. A per-vertex ripple shader on about 20 originals plus 40
  items may be heavy on phones, so turn the ripple off when `pointer: coarse`.
- **Background tabs:** rAF stops while the tab is hidden, and the dt clamp already prevents jumps. Wander timers are in video
  seconds, so nothing piles up.
- **Non-overlap:** the user asked that objects never overlap. Three UE tools do this job and could be reused for landed
  items too: the goal check (section 3.3), `Blocked` (section 3.2) and the contact "pon" (section 5). The web's ad-hoc `separate()` would then go.
- If the site drops **all** near-floor originals at start (user request), sections 3-6 apply to nothing, but 4, 5 and 7 still apply to items.

## Verification notes
Checked claim by claim against PosterRain.h/.cpp and SoftBody.h/.cpp (2026-12-07) and against Web/tools/settings_dump.json.
Corrections made:
1. **settings_dump.json is not empty.** It holds the BP values, and the spec's defaults were wrong for this scene:
   OriginalJiggleIntensity 0.3 (not 1), WaterBalloonPerJelly 3.0 (not 0.25), JellyTune.Strength 0.4 (not 1),
   FallingWobble 0.3, bReplaceOriginalObjects true, bUseFixedSeed true / seed 42, CameraViewMargin 0.08, WalkObstacles empty.
   The settings table and the section 2 intro are updated. All the other listed defaults were confirmed.
2. **Replaceability (1.1).** The spec did not say that `IsReplaceable` needs `bReplaceOriginalObjects` (C++ default false).
   In the BP it is true and all 18 switches are on. So every floor original is in Spots/DefaultSpots/OriginalQueue, gets
   claimed by aim-mode rain, freezes while "Awaited", and is popped by `EnforceGroundLimit`. This is added to 1.1, 3.2 and the
   relevance note. The "about 18" list is confirmed as exactly 18 (it matches OriginalSwitches).
3. **Selection details (1.1 steps 5-6).** The edge-floater rule needs `bDropFloatingOriginals`. The `IsVisibleFromCamera`
   formula is added (Limit 0.84). The sunken-but-visible exception needs `bHasCameraView`. Edge floaters bypass the
   walk-area skip and are nudged inside when dropped.
4. **ObstacleCircles bounds (3.3).** The spec said "colliding components only". The code calls `GetActorBounds(false, ..., true)`,
   which takes all components and includes child actors.
5. **Room occupant radius for non-Pushed Spots actors (7.4).** It is the actor's world AABB from colliding components
   (`GetActorBounds(true)`), not the mesh extent. The case is empty in this map.
6. **BalanceSoftPreset (4.1).** Its counters are shared with rain items, and the floor originals take the first draws. With R = 3
   the pattern is J B B B. The worked Intensity values for the BP are added, and so is PhaseSeed.
7. **SoftBody integration (4.4).** The exact sub-step is added (h = dt/ceil(dt·240), 1..64 steps, semi-implicit Euler), with
   TimeScale min 0.01, the ripple decaying once per tick, and `D` used directly as the `2·D·V` coefficient. Also added: the
   missed interaction that a Kinematic SoftBody adds a tiny travel stretch and an inertia slosh while an original moves, and
   the per-axis clamp [0.3, 2] in the fallback scale.
8. **TickJiggle / TickIdleItems (4.2).** Added the `EnableSoftBody` skip, the "landed + IsIdle" condition for items, the lazy
   first timer rand(0, Hi), the `FallingWobble <= 0` early-out and the BP poke strength.
9. **Manager tick order (2).** Completed it with TickGlobe, TickGrass and EnforceGroundLimit at the end.
10. **Walker probe drop rule (7.1).** It applies only when `bWalkPlanned`.
Confirmed correct with no change: the 3.2 loop, `Blocked`, PathHits/SegDistSq2D, PickOriginalWanderGoal (14 tries / 5 free,
the checks, and the return of P.Wander), GatherPendingLandings, TickContacts (discs, release/touch hysteresis, cooldown,
0.8·Speed / 1.1·Speed), PushOriginal, slide/hop/return sub-stepping, the tumble clock, TumbleRotation and its GL Euler
mapping `'ZXY'` (derived from FRotator::Quaternion), BoxHalfZ, the pose formulas, PickRoomiest, ScreenRoom, the three.js
camera mapping, the presets (Jelly/Rubber/WaterBalloon), and the web-port inventory in section 8.

