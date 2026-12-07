# PORT SPEC: start-of-play drops of floating originals, replacement (入れ替え), exclusions

Source: `Source/MyProject4/PosterRain.h` / `PosterRain.cpp` (UE 5.6). Web port: `Web/js/main.js`, `item.js`, `config.js`.
All units are UE units: cm, seconds, degrees, Z up. Coordinates in the web are `toGL(x,y,z) = (x, z, y)/100`.

---------------------------------------------------------------------------------------------------
## 0. Values actually used by the level (NewMap_Rain)

The level does not override most properties, so the C++ defaults apply. I read the saved tags in
`Content/NewMap_Rain.umap` directly. Bool tags: flag 0x10 means true.

| C++ name | DisplayName (JP) | C++ default (h:line) | **Value in NewMap_Rain** |
|---|---|---|---|
| bReplaceOriginalObjects | 元の物を入れ替える（全体） | false (h:1035) | **true** (overridden) |
| OriginalSwitches | 1 個ずつの入れ替え | empty (h:1039) | **18 entries, all bReplace = true** (list below) |
| bKeepFloorCount | (Floor) | true (h:1344) | true (not overridden) |
| bDropFloatingOriginals | (Floor) | true (h:1352) | true |
| FloatingMinHeight | (Floor) | 30 cm (h:1356) | 30 |
| FloatingEdgeMargin | (Floor) | 120 cm (h:1360) | 120 |
| bJiggleFloorOriginals | (Floor) | true (h:1364) | true |
| bAimAtVanishingSpots | (Floor) | true (h:1372) | true |
| FloorExcludes | (Floor) | {Grass, RedWeed, StemLeafy} (h:1348) | same |
| OriginalNamePrefixes | (Originals) | {SM_Mic_, SM_Dia_, SM_Ngt_, SM_GeidaiKun_} (h:1334) | same |
| OriginalRemovalsPerLanding | (Originals) | 1 (h:1338) | 1. **Not used when bKeepFloorCount is on.** |
| MaxGroundItems | (Ground) 地面に残せる数 | 40 (h:1317) | 40. **Not used when bKeepFloorCount is on.** |
| MaxActiveItems | (Spawn) 空中も含めた最大数 | 120 (h:1300) | 120 |
| ShapeShiftMeshNames | 変身する物（メッシュ名） | {SM_Mic_Pluteus, SM_Ngt_GreenSpiderCrab, SM_Mic_CopepodBlue} (h:1044) | same |
| bUniqueModels | 同じ物を同時に出さない | true (h:890) | true |
| FeatherShare | 羽のように舞う物の割合（大きめの物） ("大きめの物（と最初に落ちる物）") | 1/3 (h:924) | 1/3 |
| FeatherSeconds | 空中を舞う時間（秒） 最短・最長 | (4,10) (h:932) | (4,10) |
| bWalkAfterLanding | 着地したら歩く | true (h:936) | true |
| BounceWeight / WalkWeight / FlutterWeight | (Spawn) | 1/1/1 (h:1216-1222) | 1/1/1 |
| MotionTimeScale | 動きの速さ | 1 (h:920) | **0.3333** |
| StartDelay | (Spawn) | 0 (h:1212) | **1.0667 s** (world time) |
| bUseFixedSeed / RandomSeed | (Spawn) | false / 42 (h:1230-1233) | **true** / 42 |
| GroundZ | (Ground) | 0 | **290** |
| CameraViewMargin | (Spawn) | 0.08 (h:1308) | 0.08 |
| RemovalStyle | (Ground) 消え方 | Pop (h:1321) | Pop |
| WalkObstacles | (Ground) | empty (h:1325) | empty |
| WalkArea (box) | — | — | centre (290,-160,290), yaw 37°, half extent 440×440 |
| Item: PopDuration | — | 0.3 (h:242/454) | 0.3 (item time) |
| Item: FeatherHeight | — | (170,560) (h:437) | (170,560) |
| bManualSpawn | (Spawn) | false (h:870) | false → **automatic rain**, first tick at StartDelay, then SpawnInterval 1.5 s / SmallSpawnInterval 1.0 s (video s), CountPerSpawn 1 |
| bUseSpawnPoints / SpawnPoints | (Spawn) | — | **true, one block: PosterRainSpawnPoint_0 at (296, 105, 870)**. So every aimed rain item is *thrown in an arc from the block* onto its aim spot (LaunchTarget), it does not drop straight down (§3.2 step 5) |
| bPhysicsBounce | (Spawn) | true (h:1260) | true |
| Item setup: bPhysicsIgnoreWorldStatic | — | true (h:223), never set by the manager | true: physics bodies pass through the poster's own objects (WorldStatic) and only hit the manager's invisible floor/walls/globe collider (WorldDynamic) and other bodies |
| ObstaclePadding | (Ground) | — | 15 |
| bGrassSway | — | — | true |

(Values in the last column were re-checked against `Web/tools/settings_dump.json` / `scene_dump.json`. All 146 Models entries have bAllowBounce/Walk/Flutter = true, Scale = 0, ForwardYawOffset = 0, GroundOffset = 0, Gait = Auto, no soft-preset override.)

**Timing: item time and video time.**
- An item's own clock runs at `TimeScale = MotionTimeScale × per-motion scale`. The per-motion scales are BounceTimeScale, WalkTimeScale and FlutterTimeScale, all 1 by default (h:322-330, cpp:584-592). The clock advances by `FrameDt = min(DeltaSeconds, MaxFrameStep) × TimeScale` (cpp:1840).
- **Video (world) time:** StartDelay, SpawnInterval, the manager's timers, and FeatherSeconds as entered. FeatherSeconds is converted at spawn: `FeatherLeft = FeatherSeconds × TimeScale` in item time (cpp:724).
- **Item time:** gravity, fall, bounce and walk speeds, PopDuration (0.3 item-s, about 0.9 s on screen at 1/3), and the pop of an original. The Vanisher ages by `Dt × MotionTimeScale` (cpp:2097).
- The originals' wander uses `min(DeltaSeconds, 0.1) × max(0.05, MotionTimeScale)` (cpp:5028-5038). Items and Vanishers cap the raw frame at `MaxFrameStep = 0.25 s` before scaling (cpp:43, 1841, 2097).

---------------------------------------------------------------------------------------------------
## 1. Classifying the poster's originals at the start: `CollectOriginals` (cpp:2503-2755)

Called from BeginPlay (cpp:2227) after RefreshObstacles, CacheCameraProjection, BuildColliders and CollectSpawnPoints. Also called from RestartRain (cpp:3959).
It runs **once, on the very first frame, before the first rain spawn**. The first rain timer fires after StartDelay (cpp:2873-2877).

### 1.1 Reset (cpp:2505-2512)
`OriginalQueue = []`, `FloorTarget = 0`, and every motion and softness counter is set to 0: BalancedJelly, BalancedBalloon, MotionPicks, FeatherPicks, SmallMotionPicks, SmallFeatherPicks. The drops of the floaters are therefore the first entries of the feather-share sequence.
- The soft-preset balance counters (BalancedJelly/BalancedBalloon, WaterBalloonPerJelly = 3) are **first consumed by `AttachJiggle` of the on-floor originals** (§1.5, in shuffled order, cpp:4037 → BalanceSoftPreset), and only then by the floaters' SpawnItem.
- Random streams: `Random` is seeded with RandomSeed (42) in BeginPlay (cpp:2195); `JiggleRandom` with `RandomSeed × 7 + 3` (cpp:2224). Nothing consumes `Random` between seeding and the OnFloor shuffle. Both are UE `FRandomStream`: `seed = seed × 196314165 + 907633515 (uint32)`; `FRand = asFloat(0x3F800000 | seed >> 9) − 1`; `RandRange(a,b) = a + trunc(FRand × float(b−a+1))`; `FRandRange(a,b) = a + (b−a) × FRand`. A JS port that wants UE's exact opening must emulate this (Math.imul / >>> 0 and Float32Array).

### 1.2 Floor mode is on when (cpp:2518)
`bKeepFloorCount || bDropFloatingOriginals || bJiggleFloorOriginals || ShapeShiftMeshNames non-empty`. This is true in the level.

### 1.3 The per-actor filter, in this exact order (cpp:2526-2580)
For every `AStaticMeshActor`:
1. Skip it if it is invalid, is the **Globe**, or is hidden.
2. Skip it if it has no mesh. `Name` is the **static mesh asset name**, not the actor label.
3. **`IsFloorExcluded(Name)`**: `Name` *contains* any FloorExcludes entry (cpp:4012-4015).
   - If bGrassSway is on, `AttachGrassSway` (grass sways and is never removed).
   - Then `continue`. Grass is never counted, dropped, jiggled or replaced.
4. Skip it if the actor is in **WalkObstacles**.
5. Skip it unless `Name` *starts with* one of OriginalNamePrefixes. (The backdrop planes are skipped here.)
6. Geometry, using the mesh's own bounds `MB` (not the component bounds) and the component transform `T`:
   - `Center = T.TransformPosition(MB.Origin)`. This is the full transform, rotation included.
   - `Bottom = Center.Z − MB.BoxExtent.Z × |T.Scale.Z|`. The extent is NOT rotated, so a tilted mesh still uses its local Z half-height.
   - `Ground = (Center.X, Center.Y, GroundZ)`
   - `bFloating = Bottom > GroundZ + FloatingMinHeight` (strictly greater).
   - `bNearEdge = bFloating && bDropFloatingOriginals && FloatingEdgeMargin > 0 && IsInsideWalkArea(Ground, −FloatingEdgeMargin) && IsVisibleFromCamera(Center)`
   - `bSunkenButSeen = Bottom < GroundZ − 50 && bHasCameraView && IsVisibleFromCamera(Center)`
7. **Skip it** if `(Bottom < GroundZ − 50 && !bSunkenButSeen) || !(IsInsideWalkArea(Ground, 0) || bNearEdge)`.
   - Something more than 50 cm under the floor that the camera cannot see stays static and untouched.
   - Something not over the floor box stays static, unless it floats within 120 cm outside the box and is in the shot.
   - **Sunken rule:** an object up to any depth below the floor that the camera *can* see is treated as an **on-floor** original. It is jiggled, counted and replaceable. Example: SM_Dia_FlowerDiatom, whose bottom is 110 cm under the floor.
8. **Shape-shifter:** if `Name` is listed in ShapeShiftMeshNames (exact match) and no shape-shifter for that mesh exists yet, it becomes a shape-shifter target and `continue`.
   - Only the *first* actor met per listed mesh becomes a shifter. A second copy would fall through as a normal original.
   - This check runs **before** the floating split, so a floating shape-shifter would stay in the air and never drop.
9. Otherwise the actor goes into the `Floating` list if `Bottom > GroundZ + FloatingMinHeight`, else into the `OnFloor` list. Each entry is stored as `{Actor, Comp, Spot=(Center.X, Center.Y, GroundZ)}`.

`IsInsideWalkArea(P, inset)` (cpp:3198-3204) works in WalkArea-local axes: `|L.x| ≤ E.x − inset && |L.y| ≤ E.y − inset`. A negative inset enlarges the box.

`IsVisibleFromCamera(P)` (cpp:3206-3221) returns true if there is no fixed camera. Otherwise:
- Take `Local = CamRot.Unrotate(P − CamLoc)`. If `Local.X < 10`, return false.
- `NX = Local.Y / (Local.X × tanHalfH)` and `NY = Local.Z / (Local.X × tanHalfV)`.
- `Limit = max(0.05, 1 − 2 × CameraViewMargin)`, which is 0.84.
- The point is visible if `|NX| ≤ Limit && |NY| ≤ Limit`.
- `tanHalfH = tan(FOV/2)` with FOV the horizontal FOV (39.10°), and `tanHalfV = tanHalfH / aspect` with aspect 0.7072 (cpp:2307-2309).

### 1.4 Order and shuffle (cpp:2581-2588)
- Both lists are sorted by **actor internal name** (`StaticMeshActor_12`, …), lexicographically (not numerically: `_5` sorts after `_299`). UE's `FString <` is **case-insensitive**; irrelevant here because all names are `StaticMeshActor_N`, but use `a.toLowerCase() < b.toLowerCase()` to be exact.
- **OnFloor** is then Fisher–Yates shuffled with the seeded `Random` stream: for i from n−1 down to 1, swap(i, RandRange(0, i)).
- **Floating is NOT shuffled.** Floaters are dropped in name order.
- Resulting OriginalQueue order for seed 42 (computed by emulating FRandomStream on the 18 names sorted as above; confirm against a UE log if exactness matters): 1 Actinoptychus (_166), 2 Siphonophore (_270), 3 JellyLantern (_240), 4 CombJelly (_209), 5 Trochophore (_281), 6 OrangeBear (_299), 7 BlueShark (_289), 8 BacillariaStack (_172), 9 AmphipodCurled (_198), 10 FlowerDiatom (_5), 11 Vorticella (_284), 12 RedAnemoneCell (_261), 13 JellyBellBlue (_239), 14 PinkHaloJelly (_256), 15 JellyPinkCap (_241), 16 MysidGold (_244), 17 Acantharian (_196), 18 NeedleLong (_186).

### 1.5 The on-floor originals (cpp:2589-2632)
For each, in shuffled order:
- **If `IsReplaceable(actor)`:**
  - `Spots[actor] = Spot`, and `DefaultSpots += Spot`.
  - If bKeepFloorCount is on, `OriginalQueue += actor`. The queue order is the order in which originals get replaced.
- **Else:** `Kept++`. The original is never replaced, but it still trembles, can be bumped and wanders.
- If bJiggleFloorOriginals is on, `AttachJiggle`, which adds soft-body trembling.
- If the root is Movable (true for all of them in this level), a `FPosterPushedOriginal` is added. This drives wandering, bumping and the slow tumble. It records:
  - `HomeXY = Spot.xy`
  - `Radius = max(5, 0.45 × (Ext.X + Ext.Y))`, where Ext is the mesh extent × |scale|
  - `WanderWait = JiggleRandom[0.2, 3]`
  - `StepPhase = [0, 2π]`
  - `TumbleSeed = [0, 1000]`
  - `TumbleDir = ±1 × [0.8, 1.25]`
  - (That system is another spec area.)

`IsReplaceable(A)` (cpp:4501-4515) returns:
- false if bReplaceOriginalObjects is off;
- else the `bReplace` of the OriginalSwitches entry whose `Actor == A`;
- else **true** (an actor not in the list counts as replaceable).

### 1.6 The floaters: drop all of them now (cpp:2633-2652)
If bDropFloatingOriginals is on, then for each floater in name order:
- `bRep = true`. This is **constant**: floaters are always replaceable, even when bReplaceOriginalObjects is off, and they are never in the switch list.
- `if DropFloatingOriginal(...)`, then `Dropped++`.
- The `else Kept++` / `KeptItems` branch is dead code now.

**There is no staggering.** All floaters are spawned in the same frame, at t = 0. They differ only by height and motion. Their fall durations differ naturally:
- free fall from height h takes `sqrt(2h/980)` item-s, so 470 cm takes about 0.98 item-s, about 2.9 s on screen;
- flutterers dance for 4-10 video seconds.

### 1.7 FloorTarget (cpp:2653)
`FloorTarget = bKeepFloorCount ? OriginalQueue.Num() + Dropped : 0`. In this level that is **18 + 19 = 37**.

### 1.8 Legacy (non-keep-count) path (cpp:2711-2754)
This path is not used in this level. After the floor block, the function returns if `bKeepFloorCount || !bReplaceOriginalObjects`.
Otherwise it rebuilds `OriginalQueue` from **every** actor that is:
- prefix-matching,
- not excluded,
- not hidden (dropped floaters are already hidden),
- not a WalkObstacle,
- and replaceable.

Note that this ignores floor and visibility. The list is sorted by name and shuffled. Each landing then pops OriginalRemovalsPerLanding originals (cpp:3805-3811), and LandedQueue is a plain FIFO capped at MaxGroundItems = 40 (cpp:3873-3881). **The current web port behaves roughly like this legacy mode: a 40 cap, oldest first, with originals never popped.**

### 1.9 Result for this level

The classification was computed from `Web/tools/scene_dump.json` with the rules above. It reproduces the 18-entry switch list exactly.

**On floor, replaceable (18), all switches on:** SM_Dia_Actinoptychus, SM_Dia_BacillariaStack, SM_Dia_FlowerDiatom (sunken but seen), SM_Dia_NeedleLong, SM_Mic_Acantharian, SM_Mic_AmphipodCurled, SM_Mic_CombJelly, SM_Mic_JellyBellBlue, SM_Mic_JellyLantern, SM_Mic_JellyPinkCap, SM_Mic_MysidGold, SM_Mic_PinkHaloJelly, SM_Mic_RedAnemoneCell, SM_Mic_Siphonophore, SM_Mic_Trochophore, SM_Mic_Vorticella, SM_Ngt_BlueShark, SM_Ngt_OrangeBear.

**Floaters (19), in drop order (internal name order)**, with the motion slot from §2.3. The "rand" entries are bounce or walk at 50:50. Bottom is the height above the floor.

| # | actor | label (= mesh) | bottom above floor | scale | placed rot (P,Y,R) | motion |
|---|---|---|---|---|---|---|
| 1 | StaticMeshActor_12 | SM_GeidaiKun_Mic | 167 | 0.2 | 29.5, 121.5, 5.7 | rand |
| 2 | _169 | SM_Dia_ArrowCurved | 240 | 0.3 | 0,50,0 | rand |
| 3 | _176 | SM_Dia_CymbellaCrescent (outside box, edge rule) | 40 | 0.5 | 0,50,0 | **flutter** |
| 4 | _187 | SM_Dia_PentagonStar | 130 | 0.5 | 0,100,0 | rand |
| 5 | _188 | SM_Dia_PleurosigmaS | 470 | 0.3 | 0,50,0 | rand |
| 6 | _189 | SM_Dia_ShardPair | 150 | 0.4 | 0,50,0 | **flutter** |
| 7 | _190 | SM_Dia_SmallDiscCluster | 220 | 0.5 | 0,90,0 | rand |
| 8 | _193 | SM_Dia_TabellariaZigzag | 320 | 0.3 | 0,90,0 | rand |
| 9 | _200 | SM_Mic_BeadChain | 410 | 0.3 | 0,50,0 | **flutter** |
| 10 | _214 | SM_Mic_CrabZoea | 50 | 0.5 | 0,50,0 | rand |
| 11 | _219 | SM_Mic_DiatomDisc | 330 | 0.2 | 0,50,0 | rand |
| 12 | _221 | SM_Mic_DiatomStarColony | 130 | 0.2 | 0,50,0 | **flutter** |
| 13 | _222 | SM_Mic_Doliolid | ≈30 (just over) | 0.2 | 0,50,0 | rand |
| 14 | _227 | SM_Mic_Euglena (outside box, edge rule) | 60 | 0.3 | 0,50,0 | rand |
| 15 | _251 | SM_Mic_Paramecium | 160 | 0.3 | 0,90,0 | **flutter** |
| 16 | _253 | SM_Mic_PhronimaBarrel | ≈30 (just over) | 0.2 | 0,50,0 | rand |
| 17 | _275 | SM_Mic_SunOrb | 40 | 0.2 | 0,50,0 | rand |
| 18 | _291 | SM_Ngt_DarkConeTree | 99 | 0.5 | 7.6, 49.6, −6.5 | **flutter** |
| 19 | _294 | SM_Ngt_GlowBowlLamp (inside box, not in shot, still drops) | 60 | 0.2 | 0,50,0 | rand |

- **Shape-shifters (3):** SM_Mic_CopepodBlue, SM_Mic_Pluteus, SM_Ngt_GreenSpiderCrab.
- **Grass and other excluded meshes (21):** SM_GrassClump4_Mic ×5, SM_GrassStrip_Mic_len* ×15, SM_Ngt_RedWeed, SM_StemLeafy_Mic.
- **Globe:** StaticMeshActor_9.
- **Backdrop planes:** Plane2, Plane8 (wrong prefix).

The rows marked "≈30" are on the 30 cm threshold (Doliolid 30.025, PhronimaBarrel 30.002). On the other side, **SM_Mic_JellyBellBlue is 29.978 cm up and counts as on-floor**; it is just as fragile. Compute with full precision and the strict `>`. Better still, ship the classification precomputed from UE (see §6).

**Resolved "rand" entries for seed 42** (same FRandomStream emulation; Random is consumed per floater as: ChooseMotion's `FRand` only when not a flutter pick → SpawnItem's `ItemSeed = RandRange(1, 2^31−2)` → `FeatherSeconds = FRandRange(4,10)` only for flutter): 1 GeidaiKun bounce, 2 ArrowCurved bounce, 3 Cymbella flutter 7.62 s, 4 PentagonStar bounce, 5 PleurosigmaS walk, 6 ShardPair flutter 7.44 s, 7 SmallDiscCluster walk, 8 TabellariaZigzag bounce, 9 BeadChain flutter 5.91 s, 10 CrabZoea walk, 11 DiatomDisc bounce, 12 DiatomStarColony flutter 8.19 s, 13 Doliolid bounce, 14 Euglena walk, 15 Paramecium flutter 5.78 s, 16 PhronimaBarrel walk, 17 SunOrb walk, 18 DarkConeTree flutter 7.50 s, 19 GlowBowlLamp bounce. (Bounce floaters are physics bodies, §2.5.) After the floaters the three shape-shifters each take one more `Random.RandRange(1, 2^31−2)` (cpp:2696) before the first rain spawn.

---------------------------------------------------------------------------------------------------
## 2. How a floater becomes a falling item: `DropFloatingOriginal` (cpp:4053-4111)

### 2.1 Model and size
- **Model entry:** copy the `Models[]` entry whose StaticMesh is this mesh. This gives bAllowBounce, bAllowWalk and bAllowFlutter, Gait, ForwardYawOffset and the soft preset override. If there is no such entry, use a default FPosterModel.
- Then override:
  - `StaticMesh = mesh`, `SkeletalMesh = null`
  - `Model.Scale = max(|T.Scale.x|, |T.Scale.y|, |T.Scale.z|)`, a uniform scale equal to the placed size
  - `GroundOffset = 0`
- `SpawnItem(..., SizeScale = 0, ...)`. With SizeScale 0, `BaseScale = Model.Scale` (cpp:655-662), clamped to [0.01, 100]. **The floater keeps exactly its placed size.** It is NOT rerolled through SizeMin/SizeMax.

### 2.2 Start point
- `Center = T.TransformPosition(MB.Origin)`
- `Foot = (Center.X, Center.Y, Center.Z − MB.BoxExtent.Z × Model.Scale)`: the bottom centre at its placed height.
- **Nudge in from the edge (cpp:4071-4087):** in WalkArea-local space, let L be the foot position and E the box half-extent.
  - `Rad = min(max(MB.Ext.X, MB.Ext.Y) × Scale, 0.5 × min(E.x, E.y))`
  - Only if the foot is **outside** the box (`|L.x| > E.x || |L.y| > E.y`), clamp `L.x` to `±max(0, E.x − Rad)` and `L.y` to `±max(0, E.y − Rad)`. Z is kept.
- **Spot:** `Spot = (Foot.X, Foot.Y, GroundZ)` is recorded **after** this nudge but **before** the item's own clamp below.
- **Item init (cpp:719-722):**
  - `Pos = Foot`, then `Pos.Z = max(Pos.Z, Floor + 1)`.
  - `ClampToWalkArea(Pos)` with inset `min(HalfFoot, 0.45 × min(E))` (cpp:826-860), where `HalfFoot = max(Ext.X, Ext.Y) × BaseScale`; the clamp half-sizes are `max(1, E − inset)`, Z is kept.
  - Note the edge nudge above clamps **both** local axes as soon as the foot is outside in *either* axis.
  - `PushOutOfObstacles(Pos)`: the globe circle (radius `max(ext.X, ext.Y) + ObstaclePadding`) plus HalfFoot (cpp:862-876). The poster's originals are NOT obstacles here.
  - So it starts from exactly where it hung, apart from these small inward nudges.
- **Start velocity:** `State = Falling`, `Vz = 0` (cpp:766-768). It starts from rest, with no initial speed.

### 2.3 Rotation and motion
- **Rotation:** `Yaw = T.Rotator().Yaw`, passed as `InitialYaw`. Then:
  - `ActorYaw = NormalizeAxis(InitialYaw − MeshYaw)`, where MeshYaw is ForwardYawOffset, or 90 for auto inch-gait meshes that are longer in Y.
  - `Heading = ActorYaw` in radians, and `TargetHeading = Heading`.
  - For a flutterer, `FlutterDir = (cos Heading, sin Heading)`.
  - (cpp:4089, 753-763)
  - The item's visual mesh sits under the actor with relative yaw MeshYaw, so the **net visual yaw equals the placed yaw** whatever MeshYaw is. The visual is re-centred on the mesh bounds origin, so for an unrotated (pitch/roll 0) floater the copy's bounds centre coincides with the original's: no visible jump at the swap.
- **Pitch and roll are dropped.** SM_GeidaiKun_Mic (pitch 29.5) and SM_Ngt_DarkConeTree start upright (a small visible snap at t = 0).
  - Physics (bounce) floaters spawn their body at `Pos + (0,0,HalfHeight)` with rotation `(0, InitialYaw, 0)` and a random `InitialAngularVelocity = (FRandRange(−1,1) ×3) × 70` from the item's own stream (cpp:236-246), so they start tumbling while they fall.
- **Motion:** `ChooseMotion(Model)` with **bSmall = false** whatever the size (cpp:4090). Floaters always use the "big" counters and FeatherShare (1/3), never FeatherShareSmall. ChooseMotion (cpp:3161-3196) works like this:
  ```
  W = [allowBounce?max(0,BounceWeight):0, allowWalk?max(0,WalkWeight):0, allowFlutter?max(0,FlutterWeight):0]
  if sum(W) ≈ 0: W = allow flags as 1/0; if still 0 → Bounce
  N = ++MotionPicks
  if allowFlutter && floor(FeatherShare*N + 1e-3) > FeatherPicks: FeatherPicks++; return Flutter
  if W0+W1 > 0: return (Random.FRand()*(W0+W1) < W0) ? Bounce : Walk
  return allowFlutter ? Flutter : Bounce
  ```
  - With share 1/3, picks 3, 6, 9, … flutter, which is every third floater in name order (see the table).
  - The rest are 50:50 bounce or walk. FlutterWeight only matters when bounce and walk are both disallowed.
  - The counters are **not reset afterwards**. The rain's big-item picks continue from N = 20 with FeatherPicks = 6, so the next big rain item to flutter is N = 21.
- **Flutter time:** `FeatherSeconds = Random.FRandRange(min, max)` of (4, 10) in video seconds. The item turns this into item time (cpp:3702-3706, 724).
- **Other SpawnItem settings** (cpp:3679-3770), the same as rain:
  - soft preset via BalanceSoftPreset,
  - `SoftIntensity = SoftIntensityForOthers × FallingWobble × strength` (hand-made motion), `PhysicsSoftIntensity = FallingWobble × strength` (physics body),
  - `bWalkAfterLanding`,
  - `bTumble = Flutter ? bSpinFlutter : bSpinWalkers`,
  - TravelShare, WanderRadius,
  - `TravelSpots = DefaultSpots` **as it is at this moment**: all floor spots plus the spots of the floaters dropped before this one,
  - `bAimLanding = false`, no launch,
  - `TimeScale = MotionTimeScale`.
- **Bounce** uses the Chaos physics body when bPhysicsBounce is on (manager default true, h:1260).

### 2.4 Bookkeeping when the item spawned (cpp:4094-4108)
- `Spots[item] = Spot`, `DefaultSpots += Spot` (because bReplaceable is true).
- The original actor is **hidden** (`SetActorHiddenInGame(true)`), not destroyed, and added to `DroppedOriginals`. RestartRain shows it again (cpp:4126-4132).
- The item is in `ActiveItems` (cpp:3768). It is **not** in Claims or KeptItems.

### 2.5 Fall and landing (item code, shared with rain)

**Walk / hand-made bounce:**
- `Vz -= Gravity × dt` with Gravity 980; `Pos.Z += Vz × dt`; `ActorYaw += SpinRate × dt` (cpp:1395-1405).
- There is no XY motion while falling, so it lands straight below its start.
- On hitting the floor, `HandleImpact` (cpp:916-987):
  - **Walk:** `EnterWaking`, which then walks.
  - **Bounce:** bounces with `Rest = clamp(Restitution × RestitutionFactor, 0, 0.95)`, drifting sideways at `BounceDrift × [0.3, 1] × N` per bounce. When the next bounce would be below RestSpeed, it calls `EnterWaking` because bWalkAfterLanding is on.
  - `NotifyLanded` fires on the **first** floor contact (cpp:986, 905-914).

**Physics bounce** (all bounce floaters: static mesh + bPhysicsBounce): lands on the first body impact (cpp:326-354), or, failing that, once `PhysicsAge > 1` and the body is at rest (cpp:474-480). It gets up and walks once it is still and settled (cpp:474-498, `ConvertBodyToWalker`). Because of `bPhysicsIgnoreWorldStatic` the body **passes through the poster's own objects**: the first impact is the invisible floor, the globe collider, or another item's body (a mid-air hit with another body also counts as the landing).

**Flutter** (cpp:1288-1393):
- A pendulum swing around `FlutterOrigin` with amplitude `FlutterAmplitude (45) × AmpFactor [0.7, 1.3]`.
- During the feather phase it is carried by a wind around `FeatherHome` (its start XY):
  - `Calm = clamp(FeatherLeft / 1.2, 0, 1)`
  - `Wind = (Noise(Age×0.11, 101), Noise(Age×0.11, 131))` (Perlin 1D)
  - `WantVel = Wind × 1.6 × FeatherDrift(55) × SpeedFactor × Calm + (Home − Origin) × (0.15 + 0.85 × (1 − Calm))`
  - `FeatherVel = Vector2DInterpTo(FeatherVel, WantVel, dt, 0.8 + 1.2 × (1 − Calm))`; `Origin.xy += FeatherVel × dt`, then the origin is clamped to the floor box and pushed out of the globe.
  - `FeatherLeft -= dt` (item time); SpeedFactor is `[0.75, 1.25]`, AmpFactor `[0.7, 1.3]` from the item's own stream.
  - Vertical target: `Want = 20·sin(Age·1.1 + Phase) + 45·Noise − 4`.
    - Above FeatherTop: `Want ≤ −20`.
    - **Below FeatherHeight.X = 170: `Want ≥ +28`, an updraft.**
    - `Vz = FInterpTo(Vz, Want × SpeedFactor, dt, 1.5)`.
  - `FeatherTop = clamp(startHeightAboveFloor, FeatherHeight.X + 50 = 220, max(FeatherHeight.Y, 220) = 560)` (cpp:729).
  - **Consequence:** a floater that starts lower than 170 cm and is chosen to flutter first **rises** to at least 170 cm and dances between about 170 and 220 cm. Examples: CymbellaCrescent at 40, DiatomStarColony at 130, Paramecium at 160, DarkConeTree at 99, ShardPair at 150. Only after the dance does it sink.
- After the dance: `Vz = FInterpTo(Vz, −Sink, dt, 3)`, with `Sink = max(8, FlutterSpeed(85) × SpeedFactor × (0.5 + 0.9 cos²(FlutterPhase)) × (1 + 0.2 × Irr × Noise(Age×0.6, 31)))` (cpp:1302). UE's `FInterpTo` is linear-clamped: `cur + (target − cur) × clamp(dt × speed, 0, 1)`.
- bAimLanding is false, so the swing is **not** damped near the floor. It lands within about one swing of its home.
- It is clamped to the floor box and pushed out of the globe each step.
- On landing: `EnterWaking(max(N, 0.35))`, then it walks.

### 2.6 After landing: the floater is rain from now on
In `HandleLanding` (cpp:3788-3813):
- `LandedQueue.AddUnique(item)`, in landing order.
- It has no claim, so it pops no one.
- `ShakeNear(itemLoc, 1)`: originals within LandingShakeRadius (300, 2D distance) tremble with `AddWobble(1 − D/300)` (cpp:4265-4283).
- `EnforceGroundLimit()`.

From then on it is a normal walker:
- It wanders or travels (TravelShare 1/3) and tumbles. The walking spec covers this.
- It **can be removed later**. It sits in LandedQueue in landing order, so floaters are the *oldest arrivals*.
- After all 18 floor originals have been replaced, the next victims are the floaters, in the order they landed, then the rain in landing order (§3).

---------------------------------------------------------------------------------------------------
## 3. Replacement (入れ替え) with keep-floor-count (the mode the level uses)

### 3.1 Data
- **`OriginalQueue`:** replaceable on-floor originals, in shuffled order. An entry leaves the queue when it pops.
- **`LandedQueue`:** items that have landed (rain and floaters), oldest first.
- **`Spots`:** a map from each floor occupant (original or item) to its placement point. For originals this is the home spot; for rain it is the aimed spot; for floaters it is the foot spot. Spots are updated to an occupant's current position when it is claimed.
- **`DefaultSpots`:** the poster's 37 places (18 floor spots and 19 floater foot spots).
- **`Claims`:** a map from a falling item to the occupant it will replace.
- **`FloorTarget`:** 37.

### 3.2 When the rain spawns: SpawnOne (cpp:3296-3431)
1. If `ActiveItems.Num() ≥ MaxActiveItems (120)`, return. ActiveItems holds every live item, falling or landed.
2. **Uniqueness (bUniqueModels):**
   - `GatherSceneMeshes` (cpp:4517-4569) collects the meshes of: **every visible StaticMeshActor in the level**, not only classified originals (standing floor originals, but also grass, the globe, backdrop planes, and any prefix-matching actor that was skipped by §1.3 as off-floor/unseen and so stays static — those models can therefore never rain); hidden ones (dropped floaters, shifter sources, popped originals) do not count. Plus every ActiveItem (falling, landed or removing, including the floater copies), every physics body still popping (Vanisher targets that are soft-body actors), and each shape-shifter's **current** mesh.
   - Models in that set are not eligible.
   - If none are eligible, `FreeOneModel()` (cpp:3466-3526):
     - If any Vanisher actor exists (an original or a physics body popping) or any ActiveItem is removing: return true (wait).
     - Otherwise pop (no replacement arrives on its spot, so the floor drops to 36 and the refill path of §3.3 fills it later) the first unclaimed original in OriginalQueue whose mesh is one of the Models.
     - Otherwise pop the first unclaimed LandedQueue item whose visual asset is one of the Models.
     - If it freed or is waiting (true), the spawn returns null for this turn.
     - **If nothing could be freed (false), repeats are allowed**: every model with a mesh becomes eligible and the spawn goes on ("a repeat is better than stopping the rain").
   - Consequence: **the favourite SM_GeidaiKun_Mic cannot rain while its floater copy (or any copy) is on screen**, and no rain item duplicates a standing original.
3. Pick the model (favourite chance), the size, and `ChooseMotion(model, IsSmallSize(size))`. The pick counters are saved first.
4. **Aim mode** = `bAimAtVanishingSpots && bKeepFloorCount && FloorTarget > 0 && DefaultSpots non-empty`.
   - If it is on, call `PickAimSpot` (cpp:3528-3655). If that fails, **restore the pick counters and return null**. The rain waits a turn because every floor object already has something falling onto it.
   - Order inside SpawnOne: model pick → size → ChooseMotion → `PickSpawnPoint` → aim mode / PickAimSpot. So the motion (and its Random draws) is decided before the aim, and a failed aim rolls the counters back but not the Random stream.
5. If aimed and not from a spawn block, the start XY is the aim XY. From a spawn block it is thrown in an arc onto the spot (LaunchTarget = (Aim.x, Aim.y, GroundZ)). **The level has one active spawn block (§0), so in UE every aimed rain item is a launch from the block**, not a vertical drop.
6. After spawning: `Spots[item] = Aim`, and if the victim is valid, `Claims[item] = victim`.

### 3.3 PickAimSpot (cpp:3528-3655)
1. Call `PurgeClaims()` (cpp:3433-3464). It drops claims whose item is gone, removing, or already landed, and claims whose victim is gone, hidden or removing. It returns the set of claimed victims. It also drops dead keys from Spots.
2. Clean the queues: remove invalid or removing items from LandedQueue, and invalid or hidden actors from OriginalQueue.
3. `Adding` = the number of active items that are not removing, not landed, not claiming anyone, and not kept. **The 19 floaters still in the air count here.**
4. **Refill when something went missing:** if `OriginalQueue + LandedQueue + Adding < FloorTarget`:
   - Pick the DefaultSpot farthest from every current occupant: max over spots of min squared 2D distance (first spot wins ties).
   - Occupants are every key of `Spots` that is valid, not hidden and not removing, **plus every Pushed original that is not in Spots** (the non-replaceable ones). Positions: a *landed* item's foot; a *still-falling* item's stored Spot (its aim spot, or a floater's foot spot); an original with a Pushed entry `HomeXY + Wander + Offset`, otherwise its stored Spot.
   - `OutVictim = null`. Nobody pops, and the item simply adds one to the floor.
5. **Otherwise pick the victim** with `TryPick` over **OriginalQueue first** (in shuffled order), **then LandedQueue** (oldest first). The candidate must be valid, visible, not claimed, and not removing, and it must have a Spot or be an item.
   - **Original:** aim at `HomeXY + Wander` (note: **without** the bump `Offset`, unlike the refill path; Z = the stored Spot's Z = GroundZ) and set Spots[victim] to that. If it has no Pushed entry, the stored home Spot is used. While claimed it stops wandering (cpp:5031, the `Awaited` set).
   - **Item:** aim at its current foot `(x, y, GroundZ)`, set Spots, and call `Walker->HoldStill()` (`bHold = true; MoveBlend = 0`, never cleared). It stands and waits (`bHold`, cpp:1134-1139). If it is bumped it only shivers (cpp:362-368).
     - `bHold` only acts in `StepWalk` and `Knock`. A victim that is in LandedQueue but still bouncing (hand-made bounce, or a physics body not yet converted to a walker) keeps moving until it starts walking, so the arrival can land beside it. Items are eligible victims from their *first* floor contact, not from when they start walking.
6. If nothing is free, return false.

At the start of play this gives OriginalQueue 18, LandedQueue 0 and Adding 19, a total of 37 that is not below 37. (By the first rain tick at 1.07 s the lowest hand-made fallers, e.g. PhronimaBarrel, walk, 30 cm → √(60/980) = 0.25 item-s ≈ 0.74 s, have already landed and moved from Adding to LandedQueue; the sum is unchanged.) So **the first rain items aim at the floor originals in OriginalQueue order.** At most 37 rain items can be in the air at once, one per floor occupant.

### 3.4 The pop: HandleLanding (cpp:3788-3813) → RemoveOccupant (cpp:3657-3677)
When an aimed item first touches down:
- It is added to LandedQueue.
- `Claims.RemoveAndCopyValue(item)` returns the victim, and `RemoveOccupant(victim)` runs:
  - **Victim is an item:** remove it from LandedQueue and call `BeginRemoval(Pop)`: grow, then shrink, with a crumb burst at t = 0.55 over PopDuration 0.3 item-s.
  - **Victim is an original still in OriginalQueue:** remove it from the queue and call `RemoveOriginal` (cpp:2784-2856):
    - Its jiggle soft body is removed, the materials restored and the home transform recorded for RestartRain.
    - It is removed from `Pushed`.
    - A `Vanisher` pops it with the same style and timings, scaled by MotionTimeScale.
    - The actor ends up hidden.

So **the arrival lands on the victim's spot and the victim pops at the moment of landing.** The floor count does not change (+1 −1).
- `bReplaceOriginalObjects && !bKeepFloorCount` (the legacy per-landing removal) is false here, so nothing else is removed.
- Then `EnforceGroundLimit()` runs.

### 3.5 EnforceGroundLimit (cpp:3815-3882), also called every Tick (cpp:5240)
With **bKeepFloorCount** on:
```
Target = max(FloorTarget, 1)                       // 37; if FloorTarget were 0 each arrival pops the previous one
clean OriginalQueue (invalid/hidden) and LandedQueue (invalid/removing)
if OriginalQueue + LandedQueue <= Target: return
Claimed = PurgeClaims()
while OriginalQueue + LandedQueue > Target (guard 1000):
    Pick = first unclaimed in OriginalQueue, else first unclaimed in LandedQueue,
           else OriginalQueue[0] (or LandedQueue[0]) even if claimed
    item → LandedQueue.Remove + BeginRemoval(Pop) ; original → OriginalQueue.Remove + RemoveOriginal
```
- **Which one pops when the floor is full:** the oldest unclaimed one. Poster originals go first (in their shuffled queue order), then arrivals in landing order, so the floaters are first among the arrivals.
- **MaxGroundItems (40) and OriginalRemovalsPerLanding are ignored** in this mode.
- The count is in practice exactly 37 floor occupants. This excludes non-replaceable originals, shape-shifters and grass, which are not counted.

With bKeepFloorCount off (legacy), the floor is a FIFO of LandedQueue capped at MaxGroundItems = 40, plus RemoveNextOriginal × OriginalRemovalsPerLanding per non-kept landing (cpp:3805-3811, 2766-2782).

### 3.6 Switches (editor): RefreshOriginalSwitches (cpp:5254-5310), editor button 「一覧を作り直す」
- It lists the visible StaticMeshActors that are not the globe, are not FloorExcluded, are not a shape-shifter mesh, match a prefix, and are **not floating** (`Bottom > GroundZ + FloatingMinHeight` are skipped).
- The edge, visibility and sunken rules are *not* applied here.
- Existing on/off values are kept. New entries default to on. Each entry's Name is the actor label, and the list is sorted by Name.
- In the level, all 18 are on.

### 3.7 Other interactions
- **GatherPendingLandings** (cpp:4906-4930) includes the Spots of every item not yet landed, floaters included, plus the spots of claimed victims, each with radius `footRadius + 30`.
  - Wandering originals stop short of these (cpp:5056-).
  - Walkers avoid them too.
  - So nothing walks into the place where a floater or a rain item is about to come down.
- **TravelSpots = DefaultSpots:** travelling walkers pick their destinations among the poster's 37 places.
- **RestartRain** (cpp:3912-3961) does all of the following:
  - destroys every item;
  - calls `ReleaseFloorEffects`, which unhides the dropped floaters and clears Spots, Claims, DefaultSpots, Pushed and KeptItems;
  - finishes the Vanishers and restores the popped originals;
  - reseeds the random stream when the seed is fixed, and reseeds JiggleRandom;
  - resets `PlayStartTime` and the globe;
  - calls `CollectOriginals()` again, so the floaters drop again;
  - calls `SetSpawnMode(SpawnMode)`, so the automatic rain waits StartDelay again.

  On the web the equivalent is a page reload.

---------------------------------------------------------------------------------------------------
## 4. Excluded from everything

| What | Rule (cpp) | What happens instead |
|---|---|---|
| Globe | `Actor == Globe` (cpp:2529, also skipped in RefreshOriginalSwitches 5273) | spins (TickGlobe 5209); obstacle circle (RefreshObstacles 2496) + sphere collider (3102) |
| Hidden actors | `IsHidden()` | nothing |
| Grass etc. | mesh name contains "Grass", "RedWeed", "StemLeafy" (4012) | sways (AttachGrassSway 4176, TickGrass 4204), never counted/dropped/jiggled/replaced |
| WalkObstacles | `WalkObstacles.Contains` (2548) | obstacle circle only (empty in level) |
| Non-prefix meshes | not SM_Mic_/SM_Dia_/SM_Ngt_/SM_GeidaiKun_ (2552) | static (backdrop planes) |
| Shape-shifters | mesh name exactly in ShapeShiftMeshNames, first actor per mesh (2573-2578) | source hidden (cpp:4376), an APosterRainShapeShifter morphs into other models every ShapeShiftInterval 5 s, staggered `Interval×(k+1)/count` (2685-2702); never replaced, never dropped, not in the switch list, its current mesh blocks rain duplicates |
| Sunken & unseen | Bottom < GroundZ−50 and not visible (2569) | left untouched |
| Off-floor & not near-edge-visible-floater | (2569) | left untouched (static, floating or not) |
| Non-replaceable floor originals (switch off / global off) | IsReplaceable false (2593) | stay forever, still jiggle / wander / get bumped, not counted in FloorTarget |

---------------------------------------------------------------------------------------------------
## 5. What the web port does today, and what is missing

(Web line numbers below were re-checked against the current files: load's classification loop is main.js:116-137, the model await 143-146, chooseModel 168-177, chooseMotion 179-193, spawn 248-262, trimFloor 265-268, input 301-343.)

`main.js load()` (main.js:116-137):
- The whole poster, floaters included, is one static `scene.glb`. Nothing drops at the start: **floaters stay hanging in the air for good.**
- Floor originals are found by the label prefix, the exclude list, and `box.min.y < floorY + 0.3`, which is the world AABB within 30 cm. They are added only as *soft* obstacle circles. They never jiggle, wander, pop or get replaced.
- The globe is excluded through `export_info.json` (`info.globe`). Grass is static, with no sway.
- Shape-shifters are static, and treated as ordinary soft obstacles.

Rain:
- It is **only on tap or scroll** (main.js:300-345). There is no automatic timer and no StartDelay.
- The landing spot is the tap point (pickSpot), or a random free spot in view. There is **no aim at a victim, no claims and no HoldStill**.
- `chooseModel` (main.js:168-177) only excludes models that are already items. **It does not exclude meshes of standing poster originals**, so a rain item can duplicate an original. It also does not exclude shifter meshes.
- Flutter dance:
  - FeatherTop is `rand(170, 560)` clamped to the room under the spawn height, `clamp(min(top, room), 85, max(85, room))` (item.js:62-67). UE uses `clamp(startHeight, 220, 560)`. For a floater, the web formula `room = z − ground − 2·halfH − 40` would be small or negative (giving 85), so it must be replaced by the UE rule.
  - The updraft is there (item.js:153: `up < featherHeight[0]` → `want ≥ 28`, matches UE). But above FeatherTop the web uses `want ≤ −50` (item.js:152) where UE uses **−20**, and the web's vertical ease is exponential `1 − exp(−1.5·dt)` where UE's FInterpTo is `clamp(1.5·dt, 0, 1)`.
- Feather-share counter: the web flutters when `feathers < share·(picks+1) − 1e-6` (main.js:179-193), i.e. on picks 1, 4, 7. UE uses `floor(share·N + 0.001) > feathers`, i.e. picks 3, 6, 9. The counters are also not shared with any start drops, since there are none.
- **Floor limit:** `trimFloor` (main.js:265-268) pops the oldest *landed items* above `maxObjects = 40`. config.js:8 calls this "UE: 地面の最大個数 40", but **in the level MaxGroundItems is unused**. UE keeps the total floor population (18 originals + 19 floaters) at 37 and replaces through aimed arrivals. Originals are never popped on the web.
- The Item constructor (item.js:17-36):
  - always starts at `startZ + 2·halfH + 10`, above the top of the view;
  - takes a random heading;
  - takes its size only as `sizeScale × (model.scale > 0 ? model.scale : 1)`. Every exported model has `scale = 0` (all 146 Models entries), so passing `sizeScale = placed scale` gives exactly UE's `BaseScale = placed scale` for a floater.
  - There is no parameter for an exact start position or start yaw.
- Model loading: only 8 random models are awaited before the start (main.js:143-146). The floaters' 19 models (all present in `assets/models/`) are not guaranteed to be ready at the first frame.

**Missing for this feature area:**
1. A floater classification, using the rules of §1.3 or a precomputed list.
2. At start (when loading finishes):
   - hide each floater's scene node;
   - spawn an Item at its exact foot position, with Vz = 0, the placed yaw, the placed size and the nudges of §2.2;
   - choose the motion with the big-share counter, in name order;
   - start all of them at once.
3. Floaters landing go into the landed list and become ordinary walkers that can later be replaced.
4. Replacement:
   - an OriginalQueue (the 18, shuffled);
   - Spots, DefaultSpots and Claims;
   - aim each new arrival at the next unclaimed victim (originals first, then the oldest landed);
   - pop the victim when the arrival touches down;
   - keep the population at 37;
   - a refill path when below target;
   - a victim stands still while claimed.
5. A pop effect for originals, taken from the scene node: scale up and down plus crumbs, the same as `Item.stepRemove`.
6. Uniqueness that includes the standing originals (and shifters, if those are ported).
7. FeatherTop and feather-share formulas that match UE.

---------------------------------------------------------------------------------------------------
## 6. Suggestions for the site (for the user to decide; not in UE)

1. **Precompute the classification in UE** rather than in JS. Extend `export_glb.py`/`dump_scene.py` so that `export_info.json` carries, per actor: mesh name, world rot, scale, bounds, and a category (`floater` / `floor` / `shifter` / `grass` / `globe` / `ignored`). The JS then never has to repeat the camera-visibility and sunken rules, and the rows on the 30 cm threshold cannot flip.
2. **Use the scene node itself as the falling model** for floaters, or await the 19 floater GLBs before hiding the loading screen. Otherwise the start is delayed or pops in.
3. **Start drops on reveal, not at page load.** UE starts at frame 0 behind a fixed camera. On the site, begin the drops when the loading overlay fades (and, optionally, only once the canvas is visible), so visitors actually see things falling. All drops start at once, as in UE; an optional small stagger (e.g. 0-0.6 s) could keep 19 simultaneous starts from feeling mechanical on phones.
4. **Tap or scroll with replacement.** UE's arrivals land on the victim's spot. On the site a tap chooses a place. Three options:
   - (a) keep UE's victim order and ignore the tap position (the tap only triggers);
   - (b) pick the unclaimed victim nearest the tap, so the arrival lands near the finger and the floor stays non-overlapping;
   - (c) land at the tap and pop the oldest unclaimed, as UE's EnforceGroundLimit does.

   Option (b) keeps both "lands where I tapped" and "no overlap".
5. **No overlap (オブジェクトはかぶらない).** UE avoids duplicates through bUniqueModels across originals, items and shifters, and avoids crowding through one arrival per vacated spot plus GatherPendingLandings. Floaters fall straight down and can still land on a floor original. UE does **not** prevent that in the air: hand-made fallers only test the floor height, and physics bodies ignore WorldStatic, so both pass through the poster's own objects. The overlap is only resolved after landing, by TickContacts (landed items' discs of radius `0.85 × footRadius` against originals' `Pushed.Radius` discs: bumps/knocks, cpp:4629-) and walkers steering away. Suggestions for the web:
   - include standing originals in `chooseModel`'s exclusion;
   - nudge a floater's landing XY away from originals (radius `0.45 × (ExtX + ExtY)`) if it starts directly above one.
6. **Floor count on phones.** 37 occupants plus up to 37 in flight is heavy. Consider capping the in-flight claims, e.g. ≤ 8, on `(pointer: coarse)`.
7. **Random seed.** UE uses a fixed seed (42), so the start sequence is identical on every run. On the web each visit could be random, or seeded for the same opening every time.
8. **Open question for the user:** "デフォルトで地面の周辺にあるものも同様". It could mean that floor originals also walk (UE: bOriginalsWander, around home within 80 cm, a separate system). It could instead mean they too should start by dropping. UE does the former: floor originals do not drop.

---------------------------------------------------------------------------------------------------
## Verification notes

Checked claim by claim against PosterRain.h/.cpp (current files), `Web/tools/settings_dump.json`, `scene_dump.json` and the current Web/js files. I re-ran the §1.3 classification on scene_dump.json myself (Python, UE rotator maths and camera test). It reproduces the 18 on-floor / 19 floater / 3 shifter split, the floater order and the heights exactly. All header defaults and line numbers in §0 are correct.

Corrections and additions:
1. **§0:** added the level values that were missing and matter for the port:
   - automatic rain (bManualSpawn false), SpawnInterval 1.5 s / SmallSpawnInterval 1.0 s, CountPerSpawn 1;
   - **bUseSpawnPoints = true with one spawn block**, so UE's aimed rain is *launched in an arc from the block*, not dropped vertically;
   - bPhysicsIgnoreWorldStatic = true;
   - ObstaclePadding 15;
   - all Models have scale 0 and every motion allowed.
2. **Timing:** the originals' wander dt is `min(Δ, 0.1) × max(0.05, MTS)`. The spec had left out the 0.1 cap. Items and Vanishers cap Δ at 0.25 s.
3. **§1.1:** the soft-preset balance counters are consumed first by the on-floor originals' AttachJiggle, then by the floaters. Added the FRandomStream algorithm and the seeding (Random = 42, JiggleRandom = 42·7+3).
4. **§1.4:**
   - The name sort is lexicographic and case-insensitive (FString `<`).
   - Added the computed OriginalQueue order for seed 42.
5. **§1.9:**
   - SM_Mic_JellyBellBlue (29.978 cm) is also on the 30 cm threshold, on the on-floor side.
   - Resolved the "rand" motions and the feather seconds for seed 42 (emulated), and gave the per-floater Random consumption order.
   - The shifters consume 3 more draws afterwards.
6. **§2.2:** ClampToWalkArea half-sizes are `max(1, E − inset)`. The edge nudge clamps both axes once the foot is outside in either one.
7. **§2.3:**
   - The net visual yaw equals the placed yaw. The copy's bounds centre matches the original's, so there is no jump except the pitch/roll snap.
   - Physics floaters get a random initial angular velocity (×70) and spawn at Pos + HalfHeight.
   - Added PhysicsSoftIntensity.
8. **§2.5 (physics):**
   - Added the at-rest landing fallback.
   - Physics bodies pass through the poster's originals (bPhysicsIgnoreWorldStatic), and a mid-air hit with another body also counts as the landing.
   - The old suggestion §6.5 said "UE relies on physics" against overlap. That was wrong and is corrected there.
9. **§2.5 flutter:**
   - Added the Wind noise inputs and the FeatherVel interpolation (rate 0.8 + 1.2(1 − Calm)) through which WantVel actually acts.
   - Added the origin clamp, the SpeedFactor/AmpFactor ranges, the **Sink formula**, and FInterpTo's linear-clamped form.
10. **§2.6:** ShakeNear uses a linear falloff `1 − D/300`.
11. **§3.2 uniqueness:**
    - GatherSceneMeshes takes *every* visible StaticMeshActor in the level, not only originals. FreeOneModel also waits on any Vanisher, filters landed items by model asset, and pops without replacement.
    - The spec had omitted one case: **when nothing can be freed, repeats are allowed and the spawn continues** rather than returning null.
    - Added the order of steps inside SpawnOne, and the launch-from-block note.
12. **§3.3 refill:**
    - The occupant set also includes still-falling items, at their stored Spot, and non-replaceable Pushed originals not in Spots.
    - The victim aim for an original excludes the bump Offset, while the refill path includes it.
13. **§3.3 HoldStill:**
    - It only affects walking and knocks. Victims that are still bouncing or physics-driven keep moving.
    - Items become victims from their first floor contact.
14. **§3.3 start state:** low floaters such as PhronimaBarrel land before the first rain tick (1.07 s). The total of 37 is unchanged.
15. **§3.7 RestartRain:** it also resets PlayStartTime, JiggleRandom and the globe, and restarts the spawn timer (StartDelay again).
16. **§5 (web):**
    - Updated the stale main.js line numbers.
    - The web FeatherTop lower bound is 85.
    - The web's updraft already matches UE (≥ 28), but above FeatherTop it uses −50 vs UE −20, and an exponential ease instead of FInterpTo.
    - The web chooseMotion has a −1e-6 term.
    - `model.scale` is 0 for *all* models, not "most".
