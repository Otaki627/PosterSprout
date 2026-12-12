// Poster Rain (web) settings. Values are the Unreal level's own (Web/tools/settings_dump.json, BP_PosterManager in
// NewMap_Rain; item values are APosterRainItem defaults) unless marked "web". Units are the Unreal ones: centimetres,
// seconds, degrees. "item time" = slowed by timeScale; "video time" = seconds on screen.
const isPhone = typeof matchMedia === 'function' && matchMedia('(pointer: coarse)').matches;

export const CONFIG = {
  // ---- Pace ----
  timeScale: 0.5,               // web: the whole motion runs at half speed (UE: 動きの速さ MotionTimeScale 0.333)
  maxFrame: 0.05,               // web: longest frame step (s); UE caps items at 0.25 and originals at 0.1

  // ---- Taps and scrolling (web) ----
  tapCooldownMs: 150,           // a tap drops one (no faster than this)
  // 長押し（web）: 押した長さで大きいオブジェクトの大きさが決まる。holdMs より短い押し方は普通のタップ。
  // 押した時間が holdMs → sizeFrom、fullMs 以上 → sizeTo（その間はなめらかに大きくなる）。
  hold: { holdMs: 400, fullMs: 2000, sizeFrom: 0.4, sizeTo: 0.8 },
  tapShiftsOne: true,           // web: タップすると地面の3つの入れ替わりオブジェクトのうちランダムな1つも入れ替わる
  scrollDistancePx: 100,        // one drops for every this much scrolling
  scrollMinIntervalMs: 120,     // never faster than this while scrolling
  pendingSeconds: 2.5,          // a tap that has to wait for a model to load is dropped after this long
  maxPending: 4,

  // ---- Loading (web) ----
  assets: 'assets_web',
  dracoPath: 'https://cdn.jsdelivr.net/npm/three@0.170.0/examples/jsm/libs/draco/gltf/',
  // poolSize / poolSpare / maxLoads / shiftReserve (and maxActiveItems below) are replaced at start-up by the device tier's values
  // in js/layout-config.js (tiers); these are only the fallbacks.
  poolSize: isPhone ? 6 : 12,   // models kept loaded and ready to fall (not on screen)
  poolSpare: isPhone ? 4 : 10,  // extra loaded-but-unused models kept before the oldest are freed
  maxLoads: isPhone ? 2 : 3,    // model files downloading at once
  shiftReserve: isPhone ? 3 : 4,   // shape-shift target models kept loaded for the shifters (on top of poolSize)

  // ---- The floor ----
  groundZ: 290,                 // GroundZ
  walkArea: { x: 290, y: -160, yaw: 37, ex: 440, ey: 440 },   // WalkArea box (centre, yaw, half sizes)
  obstaclePadding: 15,          // ObstaclePadding
  dropHeightMax: 1400,          // web: rain never starts higher than this above the floor (cm)
  cameraViewMargin: 0.08,       // CameraViewMargin

  // ---- Keeping the floor count (入れ替え) ----
  keepFloorCount: true,         // bKeepFloorCount
  aimAtVanishingSpots: true,    // bAimAtVanishingSpots
  phoneFloorTarget: 25,         // web: phones keep fewer things on the floor (UE keeps 18 + 19 = 37). Now set in
                                //   js/layout-config.js (tiers.*.floorTarget, touch.floorTargetMax); unused here.
  maxActiveItems: 120,          // MaxActiveItems (空中も含めた最大数)
  uniqueModels: true,           // bUniqueModels (同じ物を同時に出さない)
  landingShakeRadius: 300,      // LandingShakeRadius

  // ---- Sizes (UE: 大きさ) ----
  sizeMin: 0.2,                 // SizeMin
  sizeMax: 0.7,                 // SizeMax
  smallShare: 0.7,              // SmallShare: 7 of 10 are the smaller half

  // ---- Motion types (UE: 動き方) ----
  featherShare: 1 / 3,          // FeatherShare (big ones, and the poster's floating ones)
  featherShareSmall: 2 / 3,     // FeatherShareSmall
  featherSeconds: [4, 10],      // FeatherSeconds (video seconds)
  bounceWeight: 1,              // BounceWeight
  walkWeight: 1,                // WalkWeight
  flutterWeight: 1,             // FlutterWeight
  favorite: { name: 'SM_GeidaiKun_Mic', chance: 0.1, largeShare: 0.7 },   // FavoriteMeshNames / Chance / LargeShare

  // ---- Falling and bouncing (APosterRainItem) ----
  gravity: 980,
  restitution: 0.58,
  restitutionFactor: [0.88, 1.08],
  maxBounceSpeed: 750,
  restSpeed: 45,
  maxSquash: 0.34,
  airStretch: 0.18,
  jiggleDamping: 6.5,
  jiggleFrequency: 4.2,
  bounceDrift: 30,
  landingWobble: 9,
  speedFactor: [0.75, 1.25],    // per item
  stepFactor: [0.8, 1.25],      // per item
  ampFactor: [0.7, 1.3],        // per item (flutter swing)

  // ---- Walking (APosterRainItem + manager) ----
  walkSpeed: 35,
  stepFrequency: 2.2,
  turnInterval: [1.5, 4],
  turnRate: 90,
  wander: 0.5,
  bankAngle: 8,
  pauseInterval: [3, 8],
  pauseDuration: [0.8, 2.2],
  wakeDuration: 0.75,
  wanderRadius: 80,             // WanderRadius (うろうろする範囲)
  travelShare: 1 / 3,           // TravelShare (別の場所へ移動する割合)
  travelRange: [150, 350],      // trip length (cm)
  travelGiveUp: 30,             // item seconds
  steerAhead: 45,               // starts steering this far before an obstacle

  // ---- Fluttering ----
  flutterSpeed: 85,
  flutterAmplitude: 45,
  flutterFrequency: 0.65,
  flutterTilt: 32,
  flutterIrregularity: 0.6,
  featherDrift: 55,
  featherHeight: [170, 560],    // FeatherHeight

  // ---- Slow turning (UE: 回転) ----
  spinWalkers: true,            // bSpinWalkers
  spinFlutter: true,            // bSpinFlutter
  spinOriginals: true,          // bSpinOriginals
  spinSecondsPerTurn: 30,       // SpinSecondsPerTurn (video seconds)
  spinTiltDegrees: 15,          // SpinTiltDegrees

  // ---- The poster's own objects on the floor (元の物) ----
  originalsWander: true,        // bOriginalsWander (元の物もうろうろする)
  originalWanderRadius: 80,     // OriginalWanderRadius
  originalWanderSpeed: 35,      // OriginalWanderSpeed (item time)
  originalWanderPause: [1, 4],  // OriginalWanderPause (video seconds)
  seekOpenSpace: true,          // bSeekOpenSpace (カメラから見て空いている方へ歩く)
  seekOpenSpaceStrength: 0.7,   // SeekOpenSpaceStrength
  originalJiggleIntensity: 0.3, // OriginalJiggleIntensity (元の物の揺らめき)
  originalJiggleInterval: [0.7, 1.8],   // OriginalJiggleInterval (video seconds)
  fallingWobble: 0.3,           // FallingWobble (idle pokes of fallen things)
  bounceOnContact: true,        // bBounceOnContact (ぶつかったら跳ね返る)
  bounceOnContactSpeed: 160,    // BounceOnContactSpeed (cm/s, item time)
  originalReturnSeconds: 3,     // OriginalReturnSeconds (video seconds)

  // ---- No overlap (web) ----
  // Footprints: a fallen thing's disc is its whole half length (max of the bounds' half X / half Y); an original's
  // is max(UE radius, its bounds' half X / half Y). (UE's contact disc is 0.85 x that and lets things overlap.)
  separateSpeed: 240,           // cm per video second the hard no-overlap push may move something (4 cm a frame at 60 fps)
  landingReserve: 30,           // cm added around a spot something is about to land on (UE GatherPendingLandings)

  // ---- Going away ----
  popDuration: 0.3,             // PopDuration (item time)
  popParticles: 28,             // PopParticleCount (UE 12; web 28 small grains, a firework burst — user 2026-12-12)

  // ---- Globe ----
  globeDegreesPerSecond: 8,     // GlobeDegreesPerSecond 地球の回る速さ（度/秒）
  globeScrollGain: 0.12,        // web: extra deg/s per px/s of scrolling (1000 px/s -> +120 deg/s; direction follows)
  globeMaxSpeed: 360,           // web: never faster than this (deg/s)
  globeSpinUpRate: 6,           // web: how quickly it catches up with the scroll (1/s)
  globeEaseSeconds: 0.5,        // web: time constant of the ease back to the base speed (~1.5-2 s to settle)
};
