# Port spec: no-overlap, landing spots, walking, contacts and removal (Poster Rain UE -> web)

Sources (read-only): `Source/MyProject4/PosterRain.h` (= **H**), `Source/MyProject4/PosterRain.cpp` (= **C**),
`Source/MyProject4/SoftBody.cpp` (= **SB**). Web port: `Web/js/item.js`, `Web/js/main.js`, `Web/js/config.js`.
Map values come from `Web/tools/scene_dump.json` (key `manager`) and `Web/tools/settings_dump.json` (key `manager`, the full
BP_PosterManager property dump of `/Game/NewMap_Rain`). Values marked "map" below were checked against settings_dump.json.

Units: cm, seconds, degrees, UE axes (X forward, Y right, Z up). Web `toGL(x,y,z) = (x, z, y)/100`.

---

## 0. The short version (what keeps things apart in UE)

UE does **not** have one general "no overlap" solver. Separation comes from 8 separate mechanisms:

| # | Mechanism | Who | Where |
|---|---|---|---|
| 1 | **Claims / aimed landing**: each new arrival is aimed at the spot of the *next object to be removed*; that object stands still and pops the moment the arrival lands. So arrivals never land on a third object. | rain items, dropped floaters, floor originals (if replaceable) | `SpawnOne` C:3296, `PickAimSpot` C:3528, `HandleLanding` C:3788 |
| 2 | **Walk-area clamp** (rotated box, inset by the foot radius) + heading reflection + 40 cm look-ahead probe | every hand-made item | `ClampToWalkArea` C:826, `StepWalk` C:1263-1274 |
| 3 | **Obstacle circles** (globe + `WalkObstacles`): hard push-out + tangent steering 45 cm ahead | every hand-made item | `PushOutOfObstacles` C:862, `StepWalk` C:1221-1237 |
| 4 | **"Pon" contacts** (跳ね返る): when two floor footprints first touch, both hop apart | landed items vs landed items / originals / shape-shifters | `TickContacts` C:4629, `Knock` C:356 |
| 5 | **Room seeking** (カメラから見て空いている方へ歩く): walk/turn/travel targets prefer the candidate with most free screen space around it | walkers, wandering originals | `PickRoomiest` C:4879, `ScreenRoom` C:4824, `GatherRoomOccupants` C:4755 |
| 6 | **Original wander path check**: originals only pick goals whose straight path is clear of everything, and never step closer into another original | floor originals | `PickOriginalWanderGoal` C:4955, `TickPushedOriginals` C:5025 |
| 7 | **Chaos physics** (Bounce items only, `bPhysicsBounce`): rigid bodies collide with each other, an invisible floor/walls and a globe sphere | physics Bounce items while airborne/rolling | `InitPhysicsBody` C:228, `BuildColliders` C:3045 |
| 8 | **Launch arc over the globe**: items thrown from the spawn block plan an arc that clears a sphere around the globe | launched items | `PlanLaunch` C:529 |

Hand-made (non-physics) items **do not collide with each other in the air**, and walkers do **not** steer around other
walkers; they only "pon" when they touch (with a 4 s per-pair cooldown, see §8). So UE can still show brief overlaps;
§13 lists them and §14 proposes the web additions that make "no two objects overlap" strict.

---

## 1. Time: item time vs video time

`MotionTimeScale` (動きの速さ, H:920, default 1, **map 0.3333**). Each item's own clock:
`Item.TimeScale = clamp(MotionTimeScale * {BounceTimeScale|WalkTimeScale|FlutterTimeScale}, 0.01, 10)` (C:585-592; the
three per-motion scales are 1, H:321-330). Per frame: `FrameDt = min(realDt, 0.25) * TimeScale` (C:1841), then sub-steps of
at most `1/120` (C:1858-1864, constant `SubStep` C:42, `MaxFrameStep` C:43).

| Value | Clock |
|---|---|
| All `APosterRainItem` UPROPERTYs (Gravity, WalkSpeed, TurnIntervalRange, PauseInterval/DurationRange, WakeDuration, TurnRate, FlutterSpeed, PopDuration, FadeDuration ...) | **item time** (so with 0.333 everything is 3x slower on screen) |
| `TravelAge > 30` give-up, walker `WanderRadius` (a distance), trip length 150-350 (distance) | item time / distances |
| `BounceOnContactSpeed` (Knock speeds, cm/s) | item time (applied to item `Vz`/`DriftVel`; physics bodies get `*TimeScale`, C:385) |
| `FeatherSeconds` (舞う時間) | **video seconds**, converted: `FeatherLeft = FeatherSeconds * TimeScale` (C:724) |
| Tumble `SpinSecondsPerTurn` | video seconds |
| Removal of items (`PopDuration` 0.3, `FadeDuration` 0.75) | item time -> 0.9 / 2.25 video s at 0.333 (C:1841, C:1811) |
| Vanisher of originals | `Age += min(dt,0.25) * MotionTimeScale` (C:2097) -> same as items |
| Burst grains | `Age += min(dt,0.25) * TimeScale` (C:1938) |
| `SpawnInterval` 1.5 (map) / `SmallSpawnInterval` 1.0 (map), `StartDelay` | **real seconds** (timers, C:2877, C:2903) |
| `TickContacts` pair cooldown `max(1.5, OriginalReturnSeconds + 1)` = 4 s | **real world seconds** (`GetTimeSeconds`, C:4681-4682) |
| Originals wander: `Dt = min(dt,0.1) * Ts` with `Ts = max(0.05, MotionTimeScale)` (C:5028,5038); speed `OriginalWanderSpeed` is in that scaled time; `WanderWait` pauses in **video** seconds (`WanderWait -= Dt/Ts`, C:5120) | mixed, as stated |
| Originals push-back: `ReturnRate = 3/(OriginalReturnSeconds*Ts)`, applied over `dt*Ts` -> returns in `OriginalReturnSeconds` **video** seconds (C:5140-5161); friction 6 /s in scaled time | |
| Shape-shifter interval / shrink 0.35 s / grow 0.7 s | **real seconds, NOT scaled** (`Dt = min(dt, 0.1)`, C:4410) |
| Jiggle intervals (`OriginalJiggleInterval` 0.7-1.8) | real seconds |

Web today: `itemDt = dt * C.timeScale` with `dt <= 0.05`, sub-steps of 1/120 (main.js `frame`). Same idea; note UE clamps the
real frame at 0.25, web at 0.05 (fine).

---

## 2. Data each object keeps

### 2.1 Item (`APosterRainItem`, H:255-655) - fields relevant here

| Field | Meaning | Set at |
|---|---|---|
| `Pos` | simulated bottom-centre (X,Y,Z) | C:715-721 |
| `Floor` | `GroundZ + Model.GroundOffset` | C:576 |
| `HalfFoot` | `max(Ext.X, Ext.Y) * BaseScale` (footprint radius, unrotated mesh bounds) | C:689 |
| `Radius` | `|Ext| * BaseScale` (3D bounding-sphere radius, used for globe avoidance in flight) | C:690 |
| `HalfHeight`, `HalfLength`, `HalfWidth` | scaled half extents (L/W follow `ForwardYawOffset`) | C:685-688 |
| `BaseScale` | `SizeScale * (Model.Scale>0 ? Model.Scale : 1)`, clamp 0.01..100 (rain); dropped floaters: `Model.Scale = max abs world scale`, `SizeScale=0` -> `BaseScale = Model.Scale` | C:652-666, C:4070 |
| `Heading`, `TargetHeading`, `TurnVelocity`, `ActorYaw` | radians / degrees | C:702-703, C:731 |
| `State` | Falling, Bouncing, Waking, Walking, Resting, Removing (H:64-72) | |
| `bLanded` | first landing happened (once) | `NotifyLanded` C:905 |
| `bAimLanding` | was aimed at a spot (flutter swing settles near the floor) | C:732 |
| `bLaunch`, `LaunchTarget` (XY), `LaunchG`, `LaunchAvoidC`, `LaunchAvoidR` | thrown from the spawn block | C:733, 744-746, 763-771 |
| `bWalkOnRest` | = manager `bWalkAfterLanding` | C:734 |
| `bWalkPlanned`, `bTravelling`, `TravelDest`, `TravelAge`, `WalkHome` | walk plan, decided once | `EnterWaking` C:999-1008 |
| `TravelShare`, `WanderRadius` (>= 10), `TravelSpots` (= manager `DefaultSpots`) | copied from setup | C:735-737 |
| `bHold` | chosen as the next victim: stand still and wait (never cleared) | `HoldStill` H:289 |
| `MoveBlend`, `bPaused`, `PauseLeft`, `NextPauseIn`, `TurnIn`, `WalkAge`, `GaitPhase` | walk state | |
| `DriftVel`, `Vz`, `ContactLeft`, `PendingVz` | bounce state | |
| `FeatherLeft`, `FeatherHome`, `FeatherVel`, `FlutterOrigin` | flutter | C:722-729 |
| `Body` | Chaos soft body actor while it is a physics Bounce item | C:280 |
| `SpaceManager` | the manager (for `PickRoomiest`) | C:3763 |
| `Random` | own `FRandomStream(Seed)` | C:572 |
| per-item randoms | `SpeedFactor` U(0.75,1.25), `StepFactor` U(0.8,1.25), `TurnIn` U(TurnMin,TurnMax), `Heading` U(-pi,pi), `NextPauseIn` U(max(.5,PI.x), max(.5,PI.y)) | C:693-713 |

### 2.2 Manager collections (H:1562-1601)

| Collection | Meaning |
|---|---|
| `ActiveItems` | every spawned item still alive (air or floor) |
| `LandedQueue` | items that have landed, **oldest first** (FIFO). Not containing `KeptItems`. |
| `OriginalQueue` | replaceable floor originals (only when `bKeepFloorCount` and `IsReplaceable`) in a seeded-shuffled order |
| `Spots : actor -> FVector` | "the place" of each floor thing: original = its placed foot point; arrival = the spot it was aimed at; dropped floater = foot point below where it floated. Updated to the current position when picked as victim (C:3627, C:3634). |
| `DefaultSpots : FVector[]` | the poster's own places (replaceable floor originals + dropped floaters). Also the `TravelSpots` for walkers. |
| `Claims : arrival item -> victim actor` | "this falling item will replace that one" |
| `KeptItems` | dropped floaters that were not replaceable (never with current code: `bRep = true` always, C:2641) |
| `FloorTarget` | number of things the floor keeps = `OriginalQueue.Num() + Dropped` (C:2655) |
| `Pushed : FPosterPushedOriginal[]` | every **Movable** floor original (replaceable or not), its wander/push state (H:821-848) |
| `ShapeShifters` | `APosterRainShapeShifter` actors |
| `ObstacleCircles : (X, Y, R)` | globe + `WalkObstacles`, `R = max(boundsExtent.X, .Y) + ObstaclePadding` (C:2482-2501) |
| `TouchingPairs`, `PairCooldown` | contact bookkeeping (§8) |
| `RoomOccupants` | per-frame cache for room seeking (§6.4) |

### 2.3 Floor original (`FPosterPushedOriginal`, H:821-848; built C:2610-2632)

`HomeXY` (foot point), `Radius = max(5, 0.45*(Ext.X+Ext.Y))` with `Ext` = mesh half extent * |component scale|,
`Wander` (offset from home, the stroll), `WanderGoal`, `WanderWait` (start U(0.2,3)), `Offset`/`Vel` (push, returns home),
`Lift`/`LiftVel` (hop when pushed), `Moving` (0..1 eased), `StepPhase`. Its current floor position is
**`HomeXY + Wander + Offset`** everywhere in the code.

### 2.4 Shape-shifter (H:745-788)

Foot centre `BottomCenter = (Center.X, Center.Y, Center.Z - Ext.Z)` (fixed), foot radius `0.35 * TargetLongest` with
`TargetLongest = 2 * max(Ext.X, Ext.Y, Ext.Z)` (Ext = mesh half extent * |component scale|, **Z included**, C:4365-4369), i.e.
`0.7 * max of all three scaled half extents` (H:760-761). Never moves. Every later model is fitted to the same `TargetLongest`.

### 2.5 Globe

Map: actor `StaticMeshActor_9` (SM_EarthRound_Mic) at (310, 170, 290), scale 1.1. World bounds extent ~ (123.7, 124.7, 127.4),
bounds origin ~ (310.1, 170.0, 417.3). Therefore:
- obstacle circle: centre (310.1, 170.0), **R ~ 124.7 + 15 = 139.7** (C:2494)
- launch-avoid sphere: centre (310.1, 170.0, 417.3), **R ~ 123.7** (`Extent.GetMin()`, C:3758)
- physics collider sphere: same centre, **R = 0.97 * 123.7 ~ 120** (C:3108)

---

## 3. Settings involved (C++ name, 日本語 DisplayName, default, map value)

Manager (`APosterRainManager`):

| C++ | DisplayName | Default (H line) | Map |
|---|---|---|---|
| `MotionTimeScale` | 動きの速さ | 1 (H:920) | **0.3333** |
| `bWalkAfterLanding` | 着地したら歩く | true (H:936) | true |
| `TravelShare` | 別の場所へ移動する割合 | 1/3 (H:940) | 0.3333 |
| `WanderRadius` | うろうろする範囲（cm） | 80 (H:944) | 80 |
| `bOriginalsWander` | 元の物もうろうろする | true (H:948) | true |
| `OriginalWanderRadius` | 元の物がうろうろする範囲（cm） | 80 (H:952) | 80 |
| `OriginalWanderSpeed` | 元の物の歩く速さ | 35 (H:956) | 35 |
| `OriginalWanderPause` | 元の物が立ち止まる時間（秒） | (1, 4) (H:960) | (1, 4) |
| `bSeekOpenSpace` | カメラから見て空いている方へ歩く | true (H:964) | true |
| `SeekOpenSpaceStrength` | 空いている方を選ぶ強さ | 0.7 (H:968) | 0.7 |
| `bBounceOnContact` | ぶつかったら跳ね返る | true (H:1022) | true |
| `BounceOnContactSpeed` | 跳ね返る強さ | 160 cm/s (H:1026) | 160 |
| `OriginalReturnSeconds` | 元の物が戻るまでの秒数 | 3 (H:1030) | 3 |
| `bReplaceOriginalObjects` | 元の物を入れ替える（全体） | false (H:1035) | **true** |
| `OriginalSwitches` | 1 個ずつの入れ替え | [] (H:1039) | **18 entries, all `replace: true`** (the 18 floor originals of §4). An actor *not* in the list also counts as replaceable (`IsReplaceable` returns true, C:4514) |
| `ShapeShiftMeshNames` | 変身する物（メッシュ名） | Pluteus, GreenSpiderCrab, CopepodBlue (H:1044) | same |
| `ShapeShiftInterval` | 変身の間隔（秒） | 5 (H:1064) | 5 |
| `bUniqueModels` | 同じ物を同時に出さない | true (H:890) | true |
| `StartDelay` | (none) | | **1.067 s** (first automatic spawn, world time) |
| `bUseFixedSeed` | (none) | | true (runs are repeatable in UE) |
| `bJiggleFloorOriginals` / `bSpinOriginals` / `SpinTiltDegrees` | | | true / true / 15 |
| `SpawnInterval` / `SmallSpawnInterval` | 降ってくる間隔（秒） 大きめの物 / 小さい物 | 1 / 1 (H:882/886) | **1.5 / 1.0** |
| `bUseSpawnPoints` | (none) | true (H:1251) | one block: `PosterRainSpawnPoint_0` at **(296.0, 104.6, 870.1)** |
| `APosterRainSpawnPoint::Weight` / `Jitter` | 選ばれやすさ / 出る位置のばらつき | 1 / 15 cm (H:734/738) | (default) |
| `SpawnArea` box | (none) | ext (250,250,20) at z+900 (C:2160) | centre (290,-160,1190), yaw 37, ext (420,420,30) - used only without blocks |
| `WalkArea` box | (none) | ext (350,350,5) (C:2169) | **centre (290,-160,290), yaw 37, ext (440,440)** |
| `GroundZ` | (none) | 0 (H:1313) | **290** |
| `MaxActiveItems` | (none) 空中も含めた最大数 | 120 (H:1300) | 120 |
| `MaxGroundItems` | (none) 地面に残せる数 | 40 (H:1317) | 40 (unused while `bKeepFloorCount`) |
| `bKeepFloorCount` | (none) 床の上の物の総数を最初の数に保つ | **true** (H:1344) | true |
| `bAimAtVanishingSpots` | (none) 次に消える物の場所をめがけて落ち… | **true** (H:1372) | true |
| `bDropFloatingOriginals` | (none) | true (H:1352) | true |
| `FloatingMinHeight` | (none) | 30 cm (H:1356) | 30 |
| `FloatingEdgeMargin` | (none) | 120 cm (H:1360) | 120 |
| `FloorExcludes` | (none) | Grass, RedWeed, StemLeafy (H:1348) | same |
| `OriginalNamePrefixes` | (none) | SM_Mic_, SM_Dia_, SM_Ngt_, SM_GeidaiKun_ (H:1334) | same |
| `OriginalRemovalsPerLanding` | (none) | 1 (H:1338) | (only when !bKeepFloorCount) |
| `RemovalStyle` | (none) 消え方 | Pop (H:1321) | Pop |
| `ObstaclePadding` | (none) | 15 (H:1329) | (default) |
| `WalkObstacles` | (none) | [] (H:1325) | [] |
| `bSpawnOnlyInCameraView` / `CameraViewMargin` | (none) | true / 0.08 (H:1304/1308) | true / 0.08 |
| `bPhysicsBounce` | (none) | true (H:1260) | true |
| `PhysicsCollisionFit` | (none) | 1 (H:1280) | |
| `bInvisibleFloor` / `bInvisibleWalls` / `InvisibleWallHeight` / `bGlobeCollider` | (none) | true / true / 500 / true (H:1284-1296) | |
| `LandingShakeRadius` | (none) | 300 (H:1368) | |
| `PopParticleCount` | (none) | 12 (H:1397) | |

Item (`APosterRainItem`, BP_FallingObject may override; no dump of BP values exists, web config assumes defaults):
`Gravity` 980 (H:339), `Restitution` 0.58 (H:343), `MaxBounceSpeed` 750 (H:347), `RestSpeed` 45 (H:351), `MaxSquash` 0.34
(H:355), `BounceDrift` 30 (H:371), `LandingWobble` 9 (H:375), `WalkSpeed` 35 (H:380), `StepFrequency` 2.2 (H:384),
`TurnIntervalRange` (1.5, 4) (H:388), `TurnRate` 90 deg/s (H:392), `Wander` 0.5 rad (H:396), `PauseIntervalRange` (3, 8)
(H:404), `PauseDurationRange` (0.8, 2.2) (H:408), `WakeDuration` 0.75 (H:412), `FlutterSpeed` 85 (H:417),
`FlutterAmplitude` 45 (H:421), `FlutterLaunchGravity` 450 (H:429), `FeatherDrift` 55 (H:433), `FeatherHeight` (170, 560)
(H:437), `FadeDuration` 0.75 (H:450), `PopDuration` 0.3 (H:454). None of these has a DisplayName.

Hard-coded constants are quoted inline below.

---

## 4. Start-up: what is on the floor, what falls (CollectOriginals C:2503-2716, DropFloatingOriginal C:4053-4111)

For each visible `AStaticMeshActor` (not the globe, mesh name starts with an `OriginalNamePrefixes` entry, not in `WalkObstacles`):

```
if FloorExcludes match (grass): sway, never counted/removed (walkers do NOT avoid grass in code)  -> skip
Center  = world centre of the mesh bounds; Bottom = Center.Z - MB.BoxExtent.Z * |scale.Z|
Ground  = (Center.X, Center.Y, GroundZ)
floating = Bottom > GroundZ + FloatingMinHeight(30)
nearEdge = floating && bDropFloatingOriginals && FloatingEdgeMargin>0
           && IsInsideWalkArea(Ground, -FloatingEdgeMargin(120))      // up to 120 cm outside the floor box
           && IsVisibleFromCamera(Center)                              // inside 1-2*0.08 = 84 % of the frame
sunkenButSeen = Bottom < GroundZ-50 && camera known && IsVisibleFromCamera(Center)
skip if (Bottom < GroundZ-50 && !sunkenButSeen) || !(IsInsideWalkArea(Ground, 0) || nearEdge)
if name in ShapeShiftMeshNames and that name not used yet -> shape-shifter (one per name)   // tested BEFORE the floating
                                                                  // split: a floating shape-shift mesh would stay in the air
else -> floating ? Floating : OnFloor
```
(`FloorExcludes` match is a substring test `MeshName.Contains(Ex)`; prefixes are `StartsWith`; shape-shift names are exact.)
(C:2526-2580.) `IsInsideWalkArea(P, inset)`: P in walk-area local frame, `|x| <= E.X - inset && |y| <= E.Y - inset` (C:3198).
`IsVisibleFromCamera`: camera-local `X >= 10`, `|Y/(X*tanH)| <= L`, `|Z/(X*tanV)| <= L`, `L = max(0.05, 1 - 2*CameraViewMargin)` (C:3206).

OnFloor list: sorted by actor name, seeded shuffle (C:2581-2587). For each:
- if `IsReplaceable` (needs `bReplaceOriginalObjects` true and its switch on **or the actor not listed at all**, C:4501-4514): `Spots[actor] = foot`, `DefaultSpots += foot`, `OriginalQueue += actor` (if `bKeepFloorCount`).
- if root is Movable (all are, in this map): add a `Pushed` entry (wander + push), §7.

Floating list (sorted by name): each is **dropped** (`DropFloatingOriginal`, C:4053):
```
Model = the rain's model entry with the same mesh (or a blank one); Scale = max |world scale|; GroundOffset = 0
Foot  = (Center.X, Center.Y, Center.Z - Ext.Z*Scale)         // its bottom, where it floats now
if Foot outside the walk box: clamp local XY into +-(E - Rad), Rad = min(max(Ext.X,Ext.Y)*Scale, 0.5*min(E.X,E.Y))
Yaw   = its placed yaw   (the item's ActorYaw = Yaw - MeshYaw, MeshYaw = Model.ForwardYawOffset or 90 for auto-Inch; C:747-757)
Motion = ChooseMotion(Model)                                   // bSmall = false: counts toward the BIG flutter share (1/3)
Item = SpawnItem(Model, Motion, Foot, SizeScale 0, &Yaw)      // no aim, no launch: falls straight from where it was
Spots[Item] = (Foot.X, Foot.Y, GroundZ); DefaultSpots += that  // bRep is always true (C:2641)
hide the placed actor
```
Then `InitializeItem` (not launched) runs `ClampToWalkArea(Pos)` (inset `min(HalfFoot, 0.45*min(E))`) and
`PushOutOfObstacles(Pos)` on the start point, so a floater hanging over the globe's circle is moved sideways out of it before it
falls, and edge floaters are pulled in a second time. Dropped floaters have `bAimLanding = false`: a Flutter floater's swing is
**not** settled near the floor (§5.9) and it lands wherever its swing/feather dance ends (clamped/pushed), not on its Spot.
A Bounce floater becomes a physics body (§9) and can land on/against other floaters.
`FloorTarget = (bKeepFloorCount ? OriginalQueue.Num() + Dropped : 0)` (C:2655).

In this map (recomputed from scene_dump with the exact rule, camera test not evaluated): **19 floaters** drop at start
(ArrowCurved, CymbellaCrescent*, PentagonStar, PleurosigmaS, ShardPair, SmallDiscCluster, TabellariaZigzag, BeadChain, CrabZoea,
DiatomDisc, DiatomStarColony, Doliolid, Euglena*, Paramecium, PhronimaBarrel, SunOrb, DarkConeTree, GlowBowlLamp, GeidaiKun_Mic;
* = outside the box but within the 120 cm edge margin, needs the camera check). Doliolid (bottom 320.025) and PhronimaBarrel
(bottom 320.003) are just above 320 and therefore **floating**; JellyBellBlue (bottom 319.98) is on the floor. This matches
`OriginalSwitches`, which lists exactly the floor originals.
Shape-shifters: Pluteus, GreenSpiderCrab, CopepodBlue (all on the floor). **18 floor originals**: Actinoptychus,
BacillariaStack, FlowerDiatom (bottom ~180, below GroundZ-50 but kept as "sunken but seen"), NeedleLong, Acantharian,
AmphipodCurled, CombJelly, JellyBellBlue, JellyLantern, JellyPinkCap, MysidGold, PinkHaloJelly, RedAnemoneCell, Siphonophore,
Trochophore, Vorticella, BlueShark, OrangeBear. All are Movable, so all wander (§7).
**The map has `bReplaceOriginalObjects = true` with every switch on**, so every floor original is replaceable: all 18 get a
`Spots` entry, go into `DefaultSpots` and into `OriginalQueue` (seeded shuffle of the name-sorted list).
**FloorTarget = 18 + 19 = 37** (if both edge floaters pass the camera test). Floor originals **are** replaced, one per arrival,
before any landed item is (§5.4).

---

## 5. Spawning and landing-spot selection

### 5.1 SpawnOne (C:3296-3431), in order

```
if ActiveItems.Num() >= MaxActiveItems(120): return
InScene = GatherSceneMeshes()   // visible static-mesh actors (floor originals!), every active item's mesh,
                                 // meshes of physics bodies still vanishing, every shape-shifter's current mesh (C:4517)
Valid = models whose mesh not in InScene
if Valid empty: if !bUniqueModels || FreeOneModel() -> return null (try next turn); else allow repeats   (C:3324-3342)
// NB: floor originals are visible static-mesh actors, so a rain model whose mesh is still standing on the floor as an
// original cannot fall until that original is gone (popped or hidden).
favourite: bFavorite = FavIdx nonempty && (RestIdx empty || rand < FavoriteChance)
SizeScale (pending pre-rolled one for the auto timer, or ResolveSizeScale); favourite: ResolveSizeScale(-1, 1-FavoriteLargeShare)
SavedPicks = motion counters
Motion = ChooseMotion(model, IsSmallSize(SizeScale))
CheckRadius = max(5, max(B.X,B.Y) * SizeScale * (Scale>0?Scale:1));  if Flutter: += FlutterAmplitude*1.3 (=58.5)
PickSpawnPoint(CheckRadius, SpawnPoint)
bFromBlock = bUseSpawnPoints && blocks exist
bAimMode = bAimAtVanishingSpots && bKeepFloorCount && FloorTarget > 0 && DefaultSpots nonempty
bAim = bAimMode && PickAimSpot(Victim, Aim)
if bAimMode && !bAim: restore SavedPicks (and the pending size) ; return null     // "everything already spoken for: wait"
if bAim && !bFromBlock: SpawnPoint.XY = Aim.XY                                      // drop straight above the spot
Item = SpawnItem(..., bAimLanding = bAim, LaunchTarget = (bAim && bFromBlock) ? (Aim.X, Aim.Y, GroundZ) : none)
if Item && bAim: Spots[Item] = Aim; if Victim valid: Claims[Item] = Victim
```

### 5.2 PickSpawnPoint (C:3223-3294)

With blocks: weighted pick, then a point within `Jitter` (default 15) on a disc: `angle U(0,2pi)`, `dist = sqrt(U) * Jitter`;
`Z = max(Z, GroundZ+1)`. Returns true.
Without blocks: up to 32 random points in `SpawnArea` (local uniform in +-extent incl. Z); reject if landing
`(P.X, P.Y, GroundZ+R)` not inside walk area inset R, or within `O.R + R` of an obstacle circle, or not visible from the camera.
Falls back to the first try (the item clamps itself).

### 5.3 PurgeClaims (C:3433-3464)

Drop every claim whose arrival is gone / removing / **already in LandedQueue**, or whose victim is gone / hidden / a removing
item. Drop `Spots` of dead actors. Returns the set of still-claimed victims.

### 5.4 PickAimSpot (C:3528-3655): the core of "never land on someone"

```
Claimed = PurgeClaims(); clean LandedQueue (dead/removing) and OriginalQueue (dead/hidden)
Adding = # ActiveItems that are alive, not removing, not landed, not claiming, not Kept     // floaters still falling count here
if OriginalQueue + LandedQueue + Adding < FloorTarget:                                     // something fell out of the world
    // refill: the DefaultSpot farthest from everything standing there now
    for each D in DefaultSpots:
        Nearest = min over Spots entries A (alive, visible, not removing) of distSq(At, D), where
            At = landed item ? its foot centre : pushed original ? HomeXY+Wander+Offset : Spots[A]
        Nearest = min(Nearest, distSq over Pushed originals that have no Spots entry)
    pick D with the largest Nearest; Victim = none; return true
TryPick(A): skip if invalid / hidden / Claimed / removing item / (no Spots entry and not an item)
    Spot = Spots[A]
    pushed original: Spot = HomeXY + Wander (where it stands, push Offset ignored); Spots[A] = Spot
    any item (every LandedQueue entry, whatever its motion; physics body -> body XY):
                     Spot = (foot.X, foot.Y, GroundZ); Spots[A] = Spot; A.HoldStill()   // stop and wait
    return true
try OriginalQueue in order, then LandedQueue in order (oldest first); none -> false
```
Consequence in **this map** (`OriginalQueue` = 18 floor originals, FloorTarget 37): at the first spawn (StartDelay 1.07 s)
`18 + 0 + 19 falling floaters = 37`, not below target, so the first arrival claims `OriginalQueue[0]`; the rain does **not**
wait for the floaters. Arrivals replace the 18 originals one by one in the shuffled order (a claimed original stops wandering,
§7, and pops when its arrival lands); only when every original is claimed/gone do arrivals aim at the **oldest unclaimed
landed item** (the dropped floaters first, as they landed first), which is held still. If `OriginalQueue` were empty (e.g.
`bReplaceOriginalObjects = false`), the first rain item could only spawn after a floater had landed.

`HoldStill()` = `bHold = true; MoveBlend = 0` (H:289). `bHold` is **never cleared** (if the claim is purged because the arrival
vanished, the victim stays frozen until it is removed; it will be the next pick anyway).

### 5.5 FreeOneModel (C:3466-3526) - only when every model is already on screen

Return true (wait) if any Vanisher exists or any item is removing. Else remove early the first unclaimed entry of
`OriginalQueue` whose mesh is a rain model, else the first unclaimed `LandedQueue` item whose mesh is a rain model
(`BeginRemoval(ResolveRemovalStyle())`); return true. Else false (repeats allowed).

### 5.6 SpawnItem setup (C:3679-3770) - the parts that matter here

`Setup.Obstacles = ObstacleCircles`, `WalkTransform/Extent` from WalkArea, `TimeScale = MotionTimeScale`,
`bWalkAfterLanding`, `TravelShare`, `WanderRadius`, `TravelSpots = DefaultSpots`, `bAimLanding`, and when launched:
`LaunchTarget`, `LaunchAvoidCenter = globe bounds origin`, `LaunchAvoidRadius = globe Extent.GetMin()`.
`OnLanded -> HandleLanding`; `SetSpaceManager(this)`.

### 5.7 Item start position (InitializeItem C:715-771)

```
Pos = spawn point; Pos.Z = max(Pos.Z, Floor+1)
if !bLaunch: ClampToWalkArea(Pos); PushOutOfObstacles(Pos)     // a thrown one starts at the block, above the globe
FlutterOrigin = Pos; FeatherHome = Pos.XY
FeatherTop = clamp(Pos.Z - Floor, FeatherHeight.X+50, max(FeatherHeight.Y, FeatherHeight.X+50))
if bLaunch && !(physics Bounce):                       // hand-made motion thrown from the block
    LaunchG = Flutter ? FlutterLaunchGravity(450) : Gravity(980)
    Vt      = Flutter ? max(8, FlutterSpeed*SpeedFactor*0.95) : 1e5
    Vz      = PlanLaunch(Pos, (LaunchTarget, Floor), LaunchG, Vt, FlightTime)
if Bounce && bPhysicsBounce && static mesh: InitPhysicsBody (§9)
```

### 5.8 Launch maths (exact)

```
LaunchRise(T, V, G, Vt):            // height gained after T s, thrown up at V, falling speed capped at Vt
    Ta = (V + Vt) / G
    T <= Ta ? V*T - 0.5*G*T^2 : V*Ta - 0.5*G*Ta^2 - Vt*(T - Ta)                       (C:499-508)

LaunchFallTime(H, V, G, Vt):        // seconds until a thing H above the floor, moving up at V, reaches it
    H = max(0,H); G = max(1,G); Vt = max(1,Vt)
    if V <= -Vt: return H / Vt
    Ta = (V+Vt)/G; Za = V*Ta - 0.5*G*Ta^2
    if H + Za <= 0: return (V + sqrt(max(0, V^2 + 2*G*H))) / G
    return Ta + (H + Za)/Vt                                                           (C:510-527)

PlanLaunch(From, To, G, Vt) -> V, OutTime:
    Dist = |From.XY - To.XY|; Base = clamp(0.1*Dist, 20, 70)
    for k in 0..11:
        Apex = max(From.Z, To.Z) + Base + 40*k
        V = sqrt(2*G*max(0, Apex - From.Z))
        OutTime = max(0.05, LaunchFallTime(From.Z - To.Z, V, G, Vt))
        if LaunchAvoidR <= 0: break
        hit = any i in 1..20: U = i/24; P = lerp(From,To,U); P.Z = From.Z + LaunchRise(OutTime*U, V, G, Vt);
              |P - LaunchAvoidC|^2 < (LaunchAvoidR + Radius)^2
        if !hit: break
    return V                                                                          (C:529-558)

LaunchStep(From, Dt, G, Vt):        // move XY toward the target so it arrives as it touches the floor
    Left = LaunchFallTime(Pos.Z - Floor, Vz, G, Vt)
    Left <= Dt ? LaunchTarget : From + (LaunchTarget - From) * (Dt / Left)            (C:560-568)
```
Per sub-step (Falling, non-flutter, C:1395-1403): `if bLaunch: Pos.XY = LaunchStep(Pos.XY, Dt, LaunchG, 1e5)`;
`Vz -= (bLaunch ? LaunchG : Gravity) * Dt`; `Pos.Z += Vz*Dt`.
Flutter launched (C:1354-1361, before its feather dance starts): `FlutterOrigin.XY = LaunchStep(FlutterOrigin.XY, Dt, LaunchG, Sink)`;
`Vz = max(Vz - LaunchG*Dt, -Sink)`. The feather dance starts only after the top of the arc (`!bLaunch || Vz <= 0`, C:1303).
When feathering a launched item, its "home" is `LaunchTarget` (C:1315); the whole swing is kept outside the sphere
`LaunchAvoidR + Radius` by projecting out along the normal (C:1337-1345, C:1375-1385); the walk-box clamp and obstacle circles
apply only below the globe's centre height (`Pos.Z < LaunchAvoidC.Z`, C:1333, C:1386).

### 5.9 Aimed landing (the swing settles): C:1366-1371

Only for flutter items with `bAimLanding`: `Hh = clamp((Pos.Z - Floor)/300, 0, 1)`; `Off *= Hh*Hh*(3-2*Hh)`.
So the leaf lands exactly on `FlutterOrigin`, which during a feather dance drifts back to `Home` in its last 1.2 s:
`Calm = clamp(FeatherLeft/1.2, 0, 1)`; `WantVel = Wind*1.6*FeatherDrift*SpeedFactor*Calm + (Home - Origin)*(0.15 + 0.85*(1-Calm))`;
`FeatherVel = Vector2DInterpTo(FeatherVel, WantVel, Dt, 0.8 + 1.2*(1-Calm))` (C:1315-1319). After the dance a non-launched
leaf eases into the sink (`Vz = FInterpTo(Vz, -Sink, Dt, 3)`, origin fixed); a **launched** leaf (bLaunch stays true until
touchdown) goes back to the launch branch: `FlutterOrigin.XY = LaunchStep(..., LaunchG, Sink)` and `Vz = max(Vz - 450*Dt, -Sink)`
(C:1354-1365), so it still homes onto `LaunchTarget`.
Bounce/Walk items fall straight (non-launched) so they land on their XY anyway; launched ones land exactly on `LaunchTarget`
(the last `LaunchStep` returns it).

---

## 6. Landing and walkers

### 6.1 HandleImpact (C:916-987)

```
Pos.Z = Floor; PushOutOfObstacles(Pos)          // (no ClampToWalkArea here)
N = clamp(ImpactSpeed / max(1, MaxBounceSpeed), 0, 1); DriftVel = 0
Bounce: Rest = clamp(Restitution*RestitutionFactor, 0, .95); Next = min(ImpactSpeed*Rest, MaxBounceSpeed); Vz=0
        Next < RestSpeed(45) ? (bWalkOnRest ? EnterWaking(N) : Resting)
                             : Bouncing with ContactDuration = lerp(.05,.11,N), PendingVz = Next,
                               DriftVel = BounceDrift(30)*U(.3,1)*N in a random direction, SpinRate *= U(.4,.8)*(+-1)
Walk:   EnterWaking(N)
Flutter: bWalkOnRest ? EnterWaking(max(N,.35)) + wobble : Resting
NotifyLanded()   // last: once only -> manager HandleLanding
```
Bouncing (C:1417-1446): during contact `Pos.Z = Floor`; in the air gravity, `Pos.XY += DriftVel*Dt`, `DriftVel *= exp(-0.8*Dt)`,
then `ClampToWalkArea(Pos)`, `PushOutOfObstacles(Pos)`; impact again at the floor. **Items do not test each other while bouncing.**

### 6.2 HandleLanding (manager, C:3788-3813) and EnforceGroundLimit (C:3815-3882)

```
HandleLanding(Item):
    if alive, not removing, not Kept:
        LandedQueue.AddUnique(Item)
        if Claims.RemoveAndCopyValue(Item, Victim) && Victim valid: RemoveOccupant(Victim)   // the one it lands on pops NOW
    ShakeNear(Item location, 1)        // floor originals within 300 cm wobble by (1 - d/300)
    if bReplaceOriginalObjects && !bKeepFloorCount: RemoveNextOriginal() x OriginalRemovalsPerLanding
    EnforceGroundLimit()

RemoveOccupant(V): item -> LandedQueue.Remove, BeginRemoval(style); original in OriginalQueue -> RemoveOriginal (Vanisher)

EnforceGroundLimit():   (also called every manager Tick, C:5236)
    clean LandedQueue
    if bKeepFloorCount:
        Target = max(FloorTarget, 1); clean OriginalQueue
        while OriginalQueue + LandedQueue > Target (guard 1000):
            Pick = first unclaimed in OriginalQueue, else first unclaimed in LandedQueue, else the first of either
            remove it (item: BeginRemoval; original: RemoveOriginal)
        return
    else: while LandedQueue > MaxGroundItems: remove LandedQueue[0]
```
Note the victim starts popping **at the arrival's touchdown**, so arrival and victim overlap for the pop (0.3 s item time =
0.9 video s), and the pop swells the victim to 1.3x first. That is the deliberate "入れ替わる" moment in UE.

### 6.3 EnterWaking: the walk plan (C:989-1009)

```
Vz = 0; State = Waking; WakeAge = 0; Heading = unwind(rad(ActorYaw)); TargetHeading = Heading + U(-1.2, 1.2)
jiggle MaxSquash*max(.35,N); wobble LandingWobble*0.7
if bWalkOnRest && !bWalkPlanned:                    // once, at the first landing
    bWalkPlanned = true; WalkHome = Pos.XY
    bTravelling = TravelShare > 0 && rand < TravelShare && PickTravelDest(TravelDest)
    TravelAge = 0
```
Waking (C:1447-1468): `TurnToward(Dt, 0, 1)`; at `WakeAge >= WakeDuration` -> Walking. The item does not move while waking.

### 6.4 PickTravelDest: trip length caps 150-350 (C:1011-1054)

```
if TravelSpots empty: return false                          // TravelSpots = manager DefaultSpots (poster places)
Here = Pos.XY; Good = []; haveFar = false
for Try in 0..23 while Good < 6:
    S = TravelSpots[randInt]; A = U(0, 2pi); R = HalfFoot + U(35, 65)      // beside the thing that stands there
    P = (S.X + cos A * R, S.Y + sin A * R, Floor); ClampToWalkArea(P); PushOutOfObstacles(P)
    Dist = |P.XY - Here|
    if 150 <= Dist <= 350: Good += P.XY; continue
    if Dist >= 150 and (!haveFar or Dist < |Far - Here|): Far = P.XY; haveFar = true      // nearest of the far ones
if Good: Out = Good[ manager.PickRoomiest(Good, HalfFoot, self) ]; return true
if haveFar: Out = Far; return haveFar
```
Note the destination is *beside* another thing's place, at `HalfFoot + 35..65` from its centre (not checked against the
other's radius, nor against walkers, except through PickRoomiest's screen room).

### 6.5 StepWalk (C:1130-1277), exact order per sub-step

```
WalkAge += Dt
if bHold: bPaused = true; PauseLeft = 1                       // frozen victim
if bPaused:
    PauseLeft -= Dt
    if PauseLeft <= 0: bPaused = false; NextPauseIn = U(max(.5,PI.x), max(.5,PI.y)); TargetHeading = Heading + U(-1.4, 1.4)
else:
    NextPauseIn -= Dt; if <= 0: bPaused = true; PauseLeft = U(max(.1,PD.x), max(.1,PD.y))
    TurnIn -= Dt
    if TurnIn <= 0:
        TargetHeading = Heading + U(-1.2, 1.2)
        // room seeking among 6 ways (k = 0 is the plain random one)
        Look = clamp(0.6*WanderRadius, 30, 80)                 // 48 cm with WanderRadius 80
        for k in 0..5: H = (k==0 ? TargetHeading : Heading + U(-1.2,1.2)); Pt = Here + dir(H)*Look
                       if k>0 && bWalkPlanned && |Pt - WalkHome| > WanderRadius: skip
        TargetHeading = Ways[ PickRoomiest(Points, HalfFoot, self) ]
        TurnIn = U(TurnMin, TurnMax)       // TurnMin = max(.1, min(range)), TurnMax = max(TurnMin, max(range))
if bWalkPlanned && !bHold:
    if bTravelling:
        TravelAge += Dt; To = TravelDest - Here
        if |To| < max(25, HalfFoot) + 20 || TravelAge > 30: bTravelling = false; WalkHome = Here    // arrived
        else: TargetHeading = Heading + delta(Heading, atan2(To)); if bPaused && PauseLeft > .6: PauseLeft = .6
    elif |Here - WalkHome| > WanderRadius: TargetHeading = Heading + delta(Heading, atan2(WalkHome - Here))
MoveBlend = FInterpTo(MoveBlend, bPaused ? 0 : 1, Dt, bPaused ? 3.5 : 1.8)     // FInterpTo: x += (t-x)*clamp(Dt*speed,0,1)
// obstacle steering (globe / WalkObstacles only)
Fwd = dir(Heading)
for O in Obstacles: D = Pos.XY - O.XY; Safe = O.R + HalfFoot
    if |D| < Safe + 45 && dot(Fwd, D) < 0: T = (-D.Y, D.X); if dot(T,Fwd) < 0: T = -T; TargetHeading = atan2(T)
TurnToward(Dt, Noise(WalkAge*0.22, 17)*Wander, 0.3 + 0.7*MoveBlend)
GaitPhase += Dt*2pi*StepFrequency*StepFactor*SpeedFactor*(0.35 + 0.65*MoveBlend)
Mod = Hop: 0.2+1.25|sin| ; Scoot/Inch: 0.3+2.2*max(0,sin) ; Waddle: 1   (1 if a walk clip plays)
Gust = 1 + 0.25*Noise(WalkAge*0.5, 3)
Speed = WalkSpeed*SpeedFactor*Mod*MoveBlend*Gust
Pos.XY += dir(Heading)*Speed*Dt
Reflected = TargetHeading; if ClampToWalkArea(Pos, &Reflected): TargetHeading = Reflected     // bounce the goal off the edge
Probe = Pos + dir(TargetHeading)*40; PH = TargetHeading; if ClampToWalkArea(Probe, &PH): TargetHeading = PH   // look ahead
PushOutOfObstacles(Pos); Pos.Z = Floor
```
`TurnToward` (C:1114-1128): `Delta = FindDeltaAngle(Heading, TargetHeading + Extra)`; `MaxTurn = rad(TurnRate)*RateScale*Dt`;
`Heading = unwind(Heading + clamp(Delta, -MaxTurn, MaxTurn))`; `TargetHeading = Heading + delta(Heading, TargetHeading)`;
`TurnVelocity = FInterpTo(TurnVelocity, deltaRate, Dt, 4)`.

`ClampToWalkArea(P, *Heading)` (C:826-860): local `Inset = min(HalfFoot, 0.45*min(E.X,E.Y))`; `EX = max(1, E.X - Inset)`,
same for Y; clamp; if clamped and a heading is given, express it in local axes and force its component to point inward on each
clamped axis (`Dir.X = -|Dir.X|` on +X etc.), back to world, `atan2`. Returns whether it clamped.

`PushOutOfObstacles(P)` (C:862-876): for each obstacle `D = P.XY - O.XY`, `Safe = O.R + HalfFoot`;
if `|D| < Safe`: `P.XY = O.XY + (|D| > 1 ? D/|D| : (1,0)) * Safe`.

**Walkers never look at other walkers, originals or shape-shifters in StepWalk.** Those are handled only by PickRoomiest
(where to aim) and TickContacts (pon on touch).

### 6.6 Room seeking (C:4755-4904)

`PickRoomiest(Candidates, SelfRadius, Self)`:
`if Candidates <= 1 || !bSeekOpenSpace || Strength <= 0 || JiggleRandom.FRand() >= SeekOpenSpaceStrength(0.7): return 0`;
else return the index with the largest `ScreenRoom`; then invalidate the occupant cache so the next chooser this frame
re-gathers.

`ScreenRoom(P, SelfR, Self)`: project with the fixed CineCamera (camera-local L = InverseTransformNoScale of world point
`(XY, GroundZ + R)`; reject `L.X < 10`):
`S = (L.Y/L.X, L.Z/L.X) / tanH` (both axes in half-widths), `Rs = R / L.X / tanH`. No CineCamera -> returns 0 for every
candidate (so index 0 wins). Self is projected with `R = max(5, SelfRadius)`.
Self: if not projectable -> -10; edge test `OutX = |L.Y/L.X|/tanH - 0.9`, `OutY = |L.Z/L.X|/tanV - 0.9`; if either > 0 ->
`-1 - max(OutX,OutY)`. Else `Room = min(1, min over occupants (not Self) of |S_o - S_me| - R_o - R_me)`.

`GatherRoomOccupants` (once per frame): every alive non-removing item: landed -> (foot, HalfFoot); not landed but has a
Spot -> (Spot, HalfFoot); travelling -> also (TravelDest, HalfFoot). Every visible pushed original: (HomeXY+Wander+Offset, R)
and, if heading somewhere (`WanderGoal` differs from `Wander` by > 1 cm on an axis), (HomeXY+WanderGoal, R). Spots of
non-item non-pushed, still visible actors: (spot, max(5, 0.45*(ext.X+ext.Y))) with ext from `GetActorBounds(onlyColliding=true)`
(world AABB). In this map every original is Movable (in `Pushed`), so this case only hits an original **during its pop**:
`RemoveOriginal` drops it from `Pushed` at once, but it stays visible (and in `Spots`) until the Vanisher hides it.
Shape-shifters (foot, 0.35*TargetLongest). Obstacle circles (XY, R, owner none). Entries whose owner is `Self` are skipped.

---

## 7. Floor originals wander (TickPushedOriginals C:5025-5207, PickOriginalWanderGoal C:4955-5023)

Per manager tick:
```
Ts = max(.05, MotionTimeScale); Dt = min(dt, .1)*Ts; Speed = max(1, OriginalWanderSpeed(35))
Awaited = PurgeClaims()                 // claimed victims wait (do not walk)
Landings = GatherPendingLandings(none)  // (spot.XY, HalfFoot + 30) of every item still in the air with a Spot,
                                        //  plus the Spot of every claim's victim (C:4906-4930)
for each pushed original P (index i):
    bumped = (|Vel.X| > 5 || |Vel.Y| > 5) || Lift > 0     // FVector2D::IsNearlyZero(5) is per axis, not the length
    if !bOriginalsWander: WanderGoal = 0                 // walk home and stay
    if visible && not Awaited && !bumped:
        if bOriginalsWander && |WanderGoal - Wander| > 1:
            if PathHits(Home+Wander, Home+WanderGoal, L.XY, P.R + L.r) for any landing L:
                WanderGoal = Wander; WanderWait = U(PauseLo, PauseHi)        // stop short, something is coming down there
        To = WanderGoal - Wander
        if |To| > 1:
            Step = min(|To|, Speed*(0.35 + 0.65*Moving)*Dt); Dir = To/|To|; Cur = Home+Wander+Offset
            Blocked(Next) = any other visible original O with |Next-OC|^2 < (P.R+O.R+5)^2 and closer than from Cur
            if !Blocked(Cur+Dir*Step): Wander += Dir*Step; WantMoving = 1
            elif bOriginalsWander: WanderGoal = Wander; WanderWait = U(PauseLo,PauseHi)
            else: try the side step (-Dir.Y, Dir.X)
        elif bOriginalsWander:
            WanderWait -= Dt/Ts                           // video seconds
            if WanderWait <= 0: WanderGoal = PickOriginalWanderGoal(P, i); WanderWait = U(PauseLo, PauseHi)
    Moving = FInterpTo(Moving, WantMoving, Dt, 4); StepPhase += Dt*2pi*1.6*Moving
    tumble (video seconds): TumbleOn -> 1 at 0.5/s, Yaw += Dir*360/SpinSecondsPerTurn*VDt*TumbleOn
push integration in 1/120 sub-steps of the scaled time (`min(dt,0.1)*Ts`), for every Pushed entry (also claimed ones):
    if |Vel.X|,|Vel.Y| <= 0.5 && |Offset.X|,|Offset.Y| <= 0.05 && Lift <= 0 && LiftVel <= 0: Vel = Offset = 0; skip
    Offset += Vel*H; Vel *= exp(-6H); Settle = 1 - clamp(|Vel|/20, 0, 1); Offset *= exp(-ReturnRate*Settle*H)
    clamp |Offset| <= max(40, 3*R); LiftVel -= 980H; Lift += LiftVel*H; floor at 0
pose: Hop = Moving*min(4, .12R)*|sin StepPhase|; waddle roll 5 deg; lift so no corner sinks; position = Home + pivot + (Wander+Offset, Lift+Hop+FloorLift)
```
`PickOriginalWanderGoal` (C:4955): up to 14 tries, max 5 free goals: `G = (U(-1,1), U(-1,1)) clamped to length 1 * R`
(`R = max(5, OriginalWanderRadius)`; a square sample clamped to the unit disc, not uniform), `W = Home + G`, paths start at
`From = HomeXY + Wander` (push `Offset` ignored). Landings come from `GatherPendingLandings(Except = this original)`, i.e. the
claim aimed at itself is left out. Free if: inside walk area inset `P.R`; path From->W not hitting any
obstacle circle (need `O.R + P.R`); not hitting any other original's current position (need `P.R + O.R + 10`) and `W` farther
than that from the other's goal; path not hitting any shape-shifter (`P.R + S.R + 10`); `W` not within
`P.R + 0.85*HalfFoot + 10` of any landed item; path not hitting any pending landing (`P.R + HalfFoot + 30`). Then
`PickRoomiest(FreePoints, P.Radius, P.Actor)`; the returned goal is the offset `G` (WanderGoal is relative to Home);
none free -> returns the current `Wander` (stay).

`PathHits(A, B, C, Need)` (C:4944): segment distance to C `>= Need` -> false; else blocked unless A is already inside and
`dot(B-A, C-A) <= 0` (walking out is allowed).

Note originals **do** look at landed items when choosing a goal, but **not while walking** (`Blocked` only checks originals),
so a walker can step into a strolling original; TickContacts then pons them apart.

---

## 8. Bounce on contact 跳ね返る (TickContacts C:4629-4753, Knock C:356-400, PushOriginal C:4610-4627)

Runs every manager tick (after `TickIdleItems`, before `TickPushedOriginals`).
```
if !bBounceOnContact || BounceOnContactSpeed <= 0: clear TouchingPairs, PairCooldown; return
Discs:
  landed, non-removing items: C = GetFootCenter() (physics: body centre; else Pos), skip if C.Z > GroundZ + 4*HalfFoot + 60,
                              r = 0.85*HalfFoot
  visible pushed originals:   C = HomeXY + Wander + Offset, r = P.Radius
  shape-shifters:             C = BottomCenter, r = 0.35*TargetLongest   (stand firm, never move)
Speed = BounceOnContactSpeed (160); T = world seconds (GetTimeSeconds); Cooldown = max(1.5, OriginalReturnSeconds + 1) (= 4)
drop PairCooldown entries with value <= T
NowSet = {}
for each pair a<b (disc order: items, then pushed originals, then shape-shifters):
    if neither is an item: skip                      // originals/shape-shifters never bump each other
    D = B.C - A.C; Dist = |D|; Touch = A.r + B.r; Release = Touch + max(8, .25*Touch)
    if Dist >= Release: skip
    key = (minId<<32)|maxId
    if key in TouchingPairs: NowSet += key; skip     // still touching: no repeat
    if Dist >= Touch: skip
    NowSet += key
    if PairCooldown[key] > T: skip
    PairCooldown[key] = T + Cooldown
    N = Dist > 1 ? D/Dist : dir(JiggleRandom U(0,2pi))
    Hit(A, -N); Hit(B, N):  item -> Knock(dir, Speed, 1.1*Speed); pushed original -> PushOriginal(dir, 0.8*Speed)
                            (shape-shifter -> nothing)
TouchingPairs = NowSet
```
`PushOriginal` does not check claims: a claimed (waiting) original can still be pushed off its spot and drift back.
`Knock(Dir, Speed, Up)` (C:356): only if ready, landed, not removing.
- `bHold` victim: only a shiver (`StartJiggle(-MaxSquash*0.3)`, `StartWobble(LandingWobble*0.6)`); it stays.
- travelling and within `150 + HalfFoot` of its `TravelDest`: stop travelling, `WalkHome = Pos.XY` (it arrived).
- physics body: `AddImpulse((D*Speed, Up) * TimeScale, velChange)`.
- hand-made: `State = Bouncing; ContactLeft = 0; Vz = Up (176); DriftVel = D*Speed (160)`; jiggle `-MaxSquash*0.4`; wobble.
  It then flies one hop (`2*176/980` = ~0.36 item s; sideways `160*(1-e^(-0.8*0.36))/0.8` = **~50 cm**, since `DriftVel`
  decays by `exp(-0.8 Dt)` and is clamped to the walk box / pushed out of obstacles each sub-step), and `HandleImpact` on
  landing (impact ~176 cm/s) re-enters Bounce (bounce motion: Next = 176*0.58*U(.88,1.08) ~ 90-110 > 45, so one or two more
  small hops) or `EnterWaking` (walk/flutter). Knock works in any state once landed (Waking, Walking, Bouncing, Resting). The walk plan is kept (`bWalkPlanned` already true) so it walks back
  toward `WalkHome` if outside `WanderRadius`.

`PushOriginal(P, Dir, Speed)`: `Vel += Dir*Speed`; `LiftVel = max(LiftVel, .45*Speed)`; if wandering: `WanderGoal = Wander`,
`WanderWait = U(.5, 1.5)`; soft-body wobble 0.9.

There is **no item-item interaction in the air** for hand-made items, and none for falling items (`HasLanded` required).

---

## 9. Physics Bounce bodies (bPhysicsBounce) and conversion to walkers

Relevant when porting because in UE every **Bounce** item with a static mesh is a Chaos rigid body (`InitPhysicsBody` C:228):
- Spawned at `Pos + (0,0,HalfHeight)`, random initial spin `U(-1,1)^3 * 70` deg/s; collision fit 1; linear damping 0.05, angular
  0.6 (SB:1023-1024); per-preset mass/friction/restitution (SB:71-95); gravity scaled by TimeScale^2 (SB:441).
- Launched: initial velocity `(sideXY / FlightTime * Make, Up)`, `Up = PlanLaunch(From, To(Floor+HalfHeight), |g|, 1e5)`,
  `Make = Damp/(1-exp(-Damp))`, `Damp = 0.05*FlightTime/TimeScale` (C:247-261). During the flight it ignores other physics
  bodies (`bFlightGhost`, C:274-279) until: `!bLaunch || Pos.Z < Floor + HalfHeight + 150 || PhysicsAge > 8` (C:460), or its
  first real landing hit (`HandleBodyImpact`: hit counts as the landing when `ImpactNormal.Z >= 0.6` and not
  (`Up > 40 + .5*HalfHeight && Off > 80`); then XY velocity *= 0.12, angular *= 0.3, C:326-354).
- Its collision proxy (SB:1059-1089, shape Auto): `Ext = mesh half extent * BaseScale`; if `min(Ext)/max(Ext) >= 0.6` a
  **sphere** of radius `mean(Ext.X,Ext.Y,Ext.Z) * CollisionFit`, else a **box** with half extents `Ext * CollisionFit`.
- It collides with: other bodies, invisible floor (a slab whose top is at GroundZ+1, reaching 50 cm past the walk box),
  invisible walls on the walk-area edges (500 high, half-thickness 10 = 20 cm thick, inner face exactly on the walk-box edge,
  i.e. no foot inset; C:3093-3100), a globe sphere (r = 0.97 * min extent). It **passes through** the poster's own objects (WorldStatic ignored, C:268-272).
- `TickPhysicsBody` (C:450-497): `Pos = body location`; below `Floor - 600` -> destroyed; `BodyStillTime` grows while
  `|v| < 6*TimeScale && |w| < 25*TimeScale deg/s` (or asleep); `bStill = BodyStillTime > 0.8`;
  `bAtRest = PhysicsAge > 1 && (softBody resting || bStill)`; not landed and at rest -> `NotifyLanded`;
  `bSettled = resting || deformation < 0.03 || BodyStillTime > 3`; landed && bWalkOnRest && bAtRest && bSettled ->
  `ConvertBodyToWalker`.
- `ConvertBodyToWalker` (C:1064-1112): refuses if the body rests on top of something
  (`body.Z - Floor > RotatedHalfHeight(tilt) + 15`); else `Pos = (body.XY, Floor)`, `ClampToWalkArea`, `PushOutOfObstacles`,
  the mesh eases from the body pose upright over `max(0.2, WakeDuration)` (righting, C:1666-1680), destroy the body,
  `EnterWaking(0.35)`.
- `GetFootCenter()` = body location while a body exists (C:402), so contacts and room use the rolling body.

Web: no physics engine. The current port treats Bounce as the hand-made bounce. For no-overlap the important consequences:
in UE physics Bounce items can rest on/against each other and roll away from their aimed spot; in the web they land exactly on
their spot. If the web emulates "bodies bump in the air", it should be a simple sphere-sphere push (see §14).

---

## 10. Removal: when and how (BeginRemoval C:1703-1783, TickRemoval C:1799-1831, VanishScale C:100-116, Burst C:1888-1964)

Items are removed only by the manager:
1. **Claim landing**: the arrival lands -> its victim `RemoveOccupant` (C:3796).
2. **EnforceGroundLimit** (every tick and after each landing): over `FloorTarget` (keep-count mode) the oldest unclaimed goes;
   otherwise FIFO over `MaxGroundItems` (C:3815-3882).
3. **FreeOneModel** when every model is on screen (C:3466).
4. **RemoveNextOriginal** per landing, only in the non-keep-count replace mode (C:3805-3811).
5. Fell below `Floor - 600` (physics) -> destroyed silently (C:464-467). `ClearSpawnedItems`/`RestartRain` (C:3884, 3912).

`BeginRemoval(Style)`: Random -> pick WhiteFade or Pop with the item's stream. Physics body -> hand to a Vanisher at the body's
pose, destroy the item at once. Else neutral pose (keep tumble), `State = Removing`.

`TickRemoval(Dt)` (item time):
```
if Pos.Z > Floor: Vz = min(Vz, 0) - Gravity*Dt; Pos.Z = max(Floor, Pos.Z + Vz*Dt)      // removed in the air: drops down
T = clamp(RemoveAge / max(.05, Pop ? PopDuration : FadeDuration), 0, 1)
Pop && T >= .55 && !burst: SpawnPopBurst()                                             // at actor + (0,0,HalfHeight)
scale = VanishScale(Pop, fallback, T); T >= 1: hide, destroy
VanishScale: Pop: T < .55 ? 1 + 0.3*sin(T/.55 * pi/2) : 1.3*(1 - (T-.55)/.45)^2
             fade: 1 + 0.07T ; fade without material: 1 - T^2
```
Burst (`InitBurst`, C:1888): `Count = PopParticleCount (12)`, `SizeK = clamp(ItemSize/30, .5, 2)` with `ItemSize = HalfFoot`;
per grain: `Dir = random unit vector, Dir.Z = |Dir.Z|*0.8 + 0.2, normalised`; `Start = Dir * ItemSize * 0.35`;
`Velocity = Dir * U(140,300) * SizeK + (0,0,U(60,160))`; `Life = U(.35,.7)`; size 1.8-4.5 cm * SizeK; position
`Start + V*t - (0,0,0.5*500*t^2)`, never below the floor; scale `* sqrt(1 - t/Life)`; material = the item's material 0;
time `* TimeScale`.
Originals use `APosterRainVanisher` with the same curve about the visual centre (C:2088-2125); bodies resting near it are woken.

Removed things stop counting for overlap as soon as they are `Removing` (contacts, room, claims all skip removing items), even
though they are visible for the pop.
A removed **floor original** (`RemoveOriginal`, C:2784): taken out of `OriginalQueue` and out of `Pushed` at once (no more
wander, contacts or room entry as a pushed original), its jiggle component is destroyed, and a Vanisher pops it at its current
transform with `TimeScale = MotionTimeScale` and the item class's `PopDuration`. The actor stays **visible** until the Vanisher
finishes (then hidden + collision off, `Finish`, C:2057), so for that 0.9 video s it still counts in `GatherSceneMeshes`
(its model cannot fall yet) and, via its `Spots` entry, as a static occupant in room seeking (§6.6) and in the refill search.

---

## 11. Shape-shifters and the globe as obstacles

- Shape-shifters never move; they are discs in TickContacts (they push items away but never get pushed, C:4671-4677), occupants
  in room seeking, and path blockers for wandering originals. **They are not in `ObstacleCircles`**, so walkers do not steer
  around them and are not pushed out; only the pon keeps walkers off them.
- The globe is the only obstacle circle in this map (R ~ 139.7; the globe spins 8 deg/s about a vertical axis through its
  bounds centre, so the circle, computed once in BeginPlay, stays valid). Walkers steer 45 cm before it and are hard-pushed out;
  **bouncing** items (airborne hops) are clamped + pushed out every sub-step; **falling Bounce/Walk items are not** clamped or
  pushed during the fall (only once at spawn if not launched, and `PushOutOfObstacles` at impact); falling **Flutter** items
  are clamped + pushed every sub-step unless launched and still above the globe's centre height; launched items fly over it
  (arc planned around the sphere, but a launched non-flutter item is not pushed out in flight); flutterers keep their swing
  outside the sphere. Grass is never an obstacle in the code.
- Shape-shifters pick only models not in the scene (`GatherSceneMeshes(…, self)`, C:4436-4449); the rain also excludes their
  current mesh (unique models).

---

## 12. Interactions summary

| A \ B | falling item | landed item / walker | floor original | shape-shifter | globe |
|---|---|---|---|---|---|
| falling item (hand-made) | none (columns can cross) | none in air; lands on its claimed victim's spot only | none in air | none | Flutter: clamp + push-out each sub-step (below globe centre if launched); Bounce/Walk: none in flight, push-out at impact; launch arc planned over it |
| falling physics Bounce | Chaos collisions (after ghost phase) | Chaos (bodies only) | passes through | passes through | sphere collider |
| landed item | - | pon on first touch, 4 s cooldown per pair; room seeking | pon (original pushed 0.8*Speed, returns in 3 video s) | pon (only the item moves) | steer + push-out |
| floor original | - | goal choice avoids landed items; pon | goal + per-step block (never steps closer) | goal path avoids | goal path avoids |

---

## 13. Where UE can still show overlaps (so the web must do better)

1. Arrival lands **into** its victim; victim pops (swelling to 1.3x) during the 0.9 video s after touchdown.
2. Hand-made falling items pass through each other and through walkers (columns are not reserved, only landing spots).
3. Walkers ignore other walkers until they touch (disc radius `0.85*HalfFoot`, i.e. 15 % visual overlap allowed); after a pon
   the pair is ignored for 4 s and while still within `Release`, so a walker can walk back into the same neighbour.
4. Travel destinations are placed `HalfFoot + 35..65` from a DefaultSpot centre without checking the occupant's radius.
5. Walkers do not avoid shape-shifters (only pon) nor grass; originals do not check walkers while stepping.
6. `HalfFoot = max(Ext.X, Ext.Y)` is an inscribed-ish circle: rectangle corners stick out by up to `sqrt(2)` when tumbled.
7. Walk-area clamp + obstacle push-out are applied after moving; at the globe/edge corner a walker can be pushed into a neighbour.
8. A held victim whose claim was purged stays frozen (bHold never cleared) - harmless but static.
9. Start-up floaters are not aimed and hold no claim: they fall straight from where they float, so two floaters above each
   other, or a floater above a floor original / shape-shifter, land on top of each other; Flutter floaters do not settle their
   swing and land off their Spot; physics-Bounce floaters pass through originals (WorldStatic ignored) and can rest on them.
10. An arrival aimed at a floor original lands at `HomeXY + Wander` (Offset ignored); if the original was pushed meanwhile
   (contacts still push claimed originals) it stands up to `max(40, 3R)` away while it pops.
11. Hand-made launched Bounce/Walk items are not pushed out of the globe circle in flight; only the planned arc keeps them clear.

---

## 14. Current web port: status for this area

Already ported (item.js / main.js):
- Hand-made fall / bounce / flutter / feather dance, impact, waking, walking with pauses, turns, meander, gait speed, MoveBlend,
  TurnToward, home pull (`wanderRadius` 80, only "wander" mode).
- `clampToFloor` (rotated box, inset = `min(inset, 0.45*min(ex,ey))`) - **no heading reflection and no 40 cm probe**.
- `pushOut` only for `hard` obstacles (the globe) with `need = o.r + r*0.6` (UE: `O.R + HalfFoot`).
- Obstacle steering in `stepWalk` (globe + floor originals as soft circles; `safe = o.r + halfFoot`, 45 cm ahead) - matches UE
  formula, but UE steers only around ObstacleCircles (globe), not originals.
- `isFree`/`pickSpot` in main.js: spawn spots avoid obstacles (`o.r + r`) and current items (`it.radius + r + 10`), rings of 25 cm
  around a tapped point, 40 random tries in view otherwise. Not in UE (UE uses claims instead).
- `separate()`: landed items softly pushed apart each frame (`need = (halfFootA + halfFootB)*0.9`, 20 % of the overlap per
  frame). Not in UE.
- Removal: `trimFloor` pops the oldest landed when over `maxObjects` (40) = UE's non-keep-count mode; pop curve and crumbs
  simplified.

Missing or different:
- **Claims / PickAimSpot / HoldStill / Spots / DefaultSpots / FloorTarget / keep-floor-count** - all missing. Web removes by
  `maxObjects`, so arrivals can land anywhere free and nothing is replaced.
- **Floating originals dropping at start** (`DropFloatingOriginal`, §4) - missing; floaters stay frozen in the GLB scene and are
  registered as soft obstacles.
- **Floor originals wandering / push / return** (§7) - missing; they are static soft obstacles.
- **Shape-shifters** - missing (static in the GLB).
- **TickContacts / Knock (跳ね返る)** - missing (replaced by `separate()`).
- **TravelShare / PickTravelDest / travel state / TravelAge cap 30 / arrival radius** - missing (everyone wanders).
- **PickRoomiest / ScreenRoom / GatherRoomOccupants** - missing (turns are purely random).
- **Spawn block + launch arc** (`PlanLaunch`, `LaunchStep`, globe avoid sphere, flutter launch gravity 450) - missing; web drops
  from `topOfView` straight above the chosen spot.
- **bAimLanding swing settle** - web always settles the flutter swing (fine: equivalent to every item being aimed).
- **Physics Bounce** - not emulated (hand-made bounce instead).
- `halfFoot` web = `max(5, 0.85*max(halfL, halfW))`; UE `HalfFoot = max(halfL, halfW)` and the 0.85 factor is applied only in
  contacts. `radius` web = `max(halfL, halfW)`; UE `Radius` = 3D diagonal.
- `SpeedFactor` web U(0.85,1.15), UE U(0.75,1.25); web lacks `StepFactor`, `RestitutionFactor`.
- Removal in the air: UE drops the item to the floor while popping; web freezes it.
- Pop curve: UE `1 + 0.3 sin(T/.55 * pi/2)` then `1.3(1-k)^2`; web `1 + 0.25 sin(pi T/.55)` then linear. Crumbs: UE 12 grains
  with the item's own material; web 10 with a fixed palette.
- Unique models: UE also excludes meshes of visible originals and shape-shifters; web only excludes falling/landed items.
- `MaxActiveItems` 120 (UE) vs `maxObjects + 20` (web).

---

## 15. Proposed web implementation for strict "no two objects overlap" (keeps UE behaviour, adds hard guarantees)

Suggested changes for the site (each is a proposal, flagged where it departs from UE):

1. **One footprint radius for everything** (proposal): `foot = hypot(halfL, halfW) * 0.85` for items (covers yaw tumble
   better than `max`), `P.Radius` for originals, `0.35*TargetLongest` for shape-shifters, globe `R`. Use a single
   `occupants()` list (items landed + aimed spots of falling items + travel destinations + originals + shape-shifters + globe),
   rebuilt once per frame, exactly like `GatherRoomOccupants`.
2. **Start of the page = UE start-up** (§4): classify the GLB's floor objects with the same rule (bottom > GroundZ+30 ->
   floating; inside walk box, or within 120 cm outside and visible), hide the floating ones and spawn an `Item` for each at its
   own place/size/yaw (`SizeScale 0`, `Model.Scale = max |scale|`, foot clamped into the box), with `ChooseMotion` and the same
   flutter shares. Floor ones become wandering originals (§7) **and, as in the map (`bReplaceOriginalObjects` true, all
   switches on), enter `originalQueue` in a seeded shuffle, so the first arrivals replace them**. The three shape-shifter meshes
   become shape-shifters.
   Proposal: before dropping, resolve start overlaps between floaters' landing spots with the same "farthest free" search as
   the refill branch (UE does not; two floaters above each other would land together).
3. **Claims for taps/scroll**: keep UE's rule "aim at the next one to remove" when the floor is at `FloorTarget`; otherwise
   (floor below target, e.g. early in a visit) use the tapped point but snap to the nearest free spot with `pickSpot`
   (already in main.js) checked against `occupants()` **plus** pending landings (`spot, foot + 30`).
4. **Victim pops before touchdown** (proposal, departs from UE): start the victim's pop when the arrival's remaining fall time
   `LaunchFallTime(Pos.Z - Floor, Vz, g, Vt) <= 0.55 * PopDuration` (item time), so the burst happens as the arrival touches
   down and the two never overlap. Keep `HoldStill` until then.
5. **Walker steering around neighbours** (proposal): in `stepWalk`, after the globe steering, treat every other occupant
   within `foot + o.r + 45` ahead of it (`dot(Fwd, D) < 0`) the same way as the globe (tangent heading). Then, after the move,
   a hard projection: for each pair closer than `ra + rb`, move both apart by half the overlap (originals and shape-shifters
   count as immovable for items; immovable pairs move only the item). Keep the pon (§8) on first contact for the look.
6. **Travel destinations** (§6.4): reject candidates within `foot + occupant.r + 10` of any occupant (UE does not check);
   keep the 150-350 cm window, the 6 candidates and `PickRoomiest`.
7. **Air**: falling items keep their reserved column: when choosing a spot also reject spots within `ra + rb` of any other
   *falling* item's spot (prevents two leaves crossing near the floor). Flutter feather dance: keep `FlutterOrigin` at least
   `ra + rb` from other airborne items' origins (cheap pairwise push in `stepFall`), since the swing amplitude is up to
   `45*1.3 = 58.5` cm.
8. **Web defaults that should change for a site** (proposals): `WanderRadius` 80 and `OriginalWanderRadius` 80 are fine on a
   PC but tight on a phone's narrow view (`resize()` shows more top/bottom, same width) - keep; set `maxObjects` to
   `FloorTarget` (keep-count mode) so the floor never fills up; skip physics Bounce (hand-made bounce is cheaper and keeps
   landings on the reserved spot); keep the per-pair pon cooldown in **page seconds** (4 s) since it is real time in UE.

Pseudo-API sketch for the web manager:
```js
world.spots = new Map();        // actorOrItem -> {x,y}
world.claims = new Map();       // arrivalItem -> victim
world.defaultSpots = [];        // [{x,y}]
world.floorTarget = 0;
world.landedQueue = [];         // oldest first
world.originalQueue = [];       // replaceable originals: all 18 floor originals in this map (shuffled)
world.originals = [];           // {node, home:{x,y}, r, wander:{x,y}, goal:{x,y}, wait, offset, vel, lift, liftVel, moving, ...}
world.shifters = [];            // {x, y, r, ...}
function pickAimSpot() { /* §5.4 */ }
function handleLanding(item) { /* §6.2 */ }
function enforceGroundLimit() { /* §6.2, called each frame and after landings */ }
function tickContacts(realDt) { /* §8, cooldown in real seconds */ }
function tickOriginals(dt) { /* §7 */ }
```

---

## Verification notes

Checked claim by claim against PosterRain.h/.cpp, SoftBody.cpp, settings_dump.json, scene_dump.json and the web port
(item.js/main.js/config.js). Corrections made:

1. **Map has `bReplaceOriginalObjects = true`** (settings_dump; the spec had assumed the default false) with 18
   `OriginalSwitches`, all `replace: true`; unlisted actors also count as replaceable (C:4514). Consequences fixed in §3, §4,
   §5.4, §15.2 and the JS sketch: all 18 floor originals get Spots/DefaultSpots and go into `OriginalQueue`;
   FloorTarget = 18 + 19 = 37; the rain starts at once (StartDelay 1.07 s) by claiming originals, it does **not** wait for a
   floater to land; originals are replaced before any landed item.
2. Start-up classification recomputed: **19 floaters** (Doliolid bottom 320.025 and PhronimaBarrel 320.003 are floating, not
   borderline), 18 floor originals (incl. FlowerDiatom as "sunken but seen"), 3 shape-shifters (§4).
3. §3 map column filled from settings_dump (was "(default)"); added StartDelay, bUseFixedSeed, jiggle/spin flags.
4. Shape-shifter foot radius: `TargetLongest = 2*max(Ext.X,Ext.Y,Ext.Z)` includes Z; shape-shift meshes are picked before the
   floating split (§2.4, §4).
5. Dropped floaters: item yaw is `placed yaw - MeshYaw`; ChooseMotion uses the big share; InitializeItem clamps + pushes the
   start point out of obstacles; floaters have bAimLanding false, so flutter floaters land off their Spot (§4, §13.9).
6. SpawnOne: `!bUniqueModels` also returns null when no model is valid; floor originals block their own model from falling (§5.1).
7. PickAimSpot TryPick: any LandedQueue item is held (not only walkers) (§5.4).
8. Launched leaf after the feather dance keeps homing with LaunchStep and LaunchG (not "sinks straight") (§5.9).
9. HandleImpact does not clamp to the walk area (§6.1).
10. **Falling Bounce/Walk items are not clamped or pushed out during the fall** (spec said every sub-step); only flutter and
   airborne bouncing items are (§11, §12, §13.11).
11. ScreenRoom: no camera -> 0; self radius max(5, r). GatherRoomOccupants: static-spot occupants use colliding-only world
   bounds and in this map only appear for an original during its pop (§6.6).
12. TickPushedOriginals: "bumped" test is per axis; rest-skip in push integration; wander goal paths start at Home+Wander and
   exclude the original's own claim; returned goal is the offset G (§7).
13. TickContacts: renamed the time variable vs. the touching set (they were both called "Now"); shape-shifters get no hit;
   PushOriginal ignores claims (§8).
14. Knock hop sideways distance ~50 cm, not ~57 (DriftVel decays exp(-0.8t)); Knock works in any landed state (§8).
15. Physics: collision proxy shape (sphere if min/max extent >= 0.6, radius = mean extent; else box) added; walls are 20 cm
   thick (half 10) with the inner face on the walk-box edge; floor slab overhangs 50 cm (§9).
16. Removal of a floor original: removed from Pushed/OriginalQueue at once but stays visible (scene meshes, Spots) until the
   Vanisher finishes (§10).
17. Added §13.9-11 (unaimed start-up floaters, aim at Home+Wander ignoring Offset, no in-flight push-out for launched items).

Confirmed unchanged (spot-checked): time scales and clocks (§1), item field formulas (HalfFoot, Radius, BaseScale), launch
maths (LaunchRise/LaunchFallTime/PlanLaunch/LaunchStep), PickSpawnPoint, PurgeClaims, FreeOneModel, refill branch,
HandleLanding/EnforceGroundLimit, EnterWaking, PickTravelDest, StepWalk order and constants, TurnToward, ClampToWalkArea,
PushOutOfObstacles, PickRoomiest, GatherPendingLandings, PathHits, TickContacts thresholds and cooldown, Knock, TickPhysicsBody,
ConvertBodyToWalker, TickRemoval/VanishScale/burst, manager tick order, and every web-port statement in §14.
