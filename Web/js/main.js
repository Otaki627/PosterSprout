// Poster Rain (web): the poster's floor scene from Unreal. When the page opens, the poster's floating objects drop
// and walk; its floor objects stroll about their homes; tapping or scrolling makes new things fall, each replacing
// one on the floor (入れ替え) so the floor keeps its count. Each visitor has their own world (nothing is shared).
//
// ==================================================================== HOW THE PARTS FIT
// All on `world` (also reachable as window.__posterRain.world):
//
//   world.onTick(fn)            fn(dt, itemDt, world) runs every frame after the motion and before rendering.
//                               dt = video seconds (clamped), itemDt = dt * CONFIG.timeScale (UE "item time").
//   world.render(dt)            draws the frame through the post (js/post.js: fog, back blur, colour grade).
//   world.resize()              fits the drawing buffer to the canvas (resize() below; a ResizeObserver calls it).
//                               world.onResize(fn) runs after every resize.
//   world.composer              the camera composition for this screen (js/layout.js; numbers in js/layout-config.js):
//                               eased after a size change; composer.landBox = where rain may land (NDC).
//   world.tier                  this device's tier { name: 'high'|'mid'|'low', settings, touch, phone, ... }.
//   world.globe                 { pivot, speed (deg/s, now), baseSpeed (UE 8), boost (deg/s added by scrolling) }.
//                               The loop turns pivot.rotation.y -= speed * dt (video time).
//   world.shapeShiftSpots       [{ x, y, r, sepR, node, name, fx, fy, kind:'shift', uid, shifter }]: the 3 shape-shift
//                               spots (UE cm). r = UE disc 0.35 * TargetLongest; sepR = the shifter's live circle
//                               (covers the model it shows now). Fixed discs for walkers, originals and landings.
//   world.shifters              ShapeShifter (js/shapeshift.js), one per spot.
//   world.modelsOnScreen()      the shifters' CURRENT models (never rained while shown).
//   world.grass                 setupGrass() result (js/grass.js), updated with world.clock.
//   world.onItem(fn)            fn(item) for every new Item (rain and the poster's floaters), right after creation.
//   world.items / world.originals   live lists of Item (js/item.js) and FloorOriginal (js/originals.js).
//   item.soft / original.soft   SoftWobble (js/soft.js) or null. Items: root > softG (soft) > visual > spin > mesh.
//                               Originals: the soft matrix is multiplied into original.node.matrix.
//   world.softCounters          jelly / water-balloon deal shared by originals (first) and items (UE order).
//   window.__posterRain         { world, spawn(kind, point), models, camera, renderer, scene, post, CONFIG, ... }
// ====================================================================
import * as THREE from 'three';
import { GLTFLoader } from 'three/addons/loaders/GLTFLoader.js';
import { DRACOLoader } from 'three/addons/loaders/DRACOLoader.js';
import { CONFIG as C } from './config.js';
import { Item, toGL, vanishScale } from './item.js';
import { FloorOriginal, tickOriginals, poseOriginals, shakeNear } from './originals.js';
import { Space } from './space.js';
import { rand, randInt, clamp, newUid, hypot2 } from './util.js';
import { createPost, markPureWhite } from './post.js';
import { setupGrass } from './grass.js';
import { ShapeShifter, SHIFT } from './shapeshift.js';
import { newSoftCounters } from './soft.js';
import { LAYOUT } from './layout-config.js';
import { detectTier, profileFor, Composer, fitSunShadow, FpsGovernor } from './layout.js';

const canvas = document.getElementById('scene');
const debugBox = document.getElementById('debug');
const DEBUG = new URLSearchParams(location.search).has('debug');
const isPhone = matchMedia('(pointer: coarse)').matches;   // touch devices (the user's phone rules: js/layout-config.js touch)
const D2R = Math.PI / 180;

// ------------------------------------------------------------------ renderer, scene, light
// Anti-aliasing comes from the post's own MSAA scene target; tone mapping and sRGB are done by the post too
// (js/post.js), so the renderer itself does neither.
// depth: false: the canvas only gets the post's full-screen triangle; the 3D's depth lives in the post's own target.
const renderer = new THREE.WebGLRenderer({ canvas, antialias: false, depth: false, powerPreference: 'high-performance' });
renderer.outputColorSpace = THREE.SRGBColorSpace;
renderer.toneMapping = THREE.NoToneMapping;
renderer.info.autoReset = false;     // the post renders several passes a frame: reset once per frame (debug stats)

// Device tier (高・中・低, js/layout-config.js tiers): picture sharpness, shadows, blur, object counts, model pool.
// Decided once here; the FPS governor (below) may only lower the sharpness, the shadows and the blur later.
const tier = detectTier(renderer);
const T = tier.settings;
C.poolSize = T.poolSize;
C.poolSpare = T.poolSpare;
C.maxLoads = T.maxLoads;
C.maxActiveItems = T.maxActive;
if (typeof T.shiftReserve === 'number') C.shiftReserve = T.shiftReserve;
let prScale = 1;                    // the FPS governor's share of the pixel ratio (1 = the tier's own)
function pixelRatioNow() {
  let base = Math.min(window.devicePixelRatio || 1, T.pixelRatioMax);
  // Big and 4K screens: at most T.maxPixels drawn points (the 3D gets a little softer there; the text stays sharp).
  if (T.maxPixels > 0) base = Math.min(base, Math.sqrt(T.maxPixels / Math.max(1, window.innerWidth * window.innerHeight)));
  return Math.max(Math.min(base, LAYOUT.fpsGovernor.minPixelRatio), base * prScale);
}
renderer.setPixelRatio(pixelRatioNow());

const scene = new THREE.Scene();
scene.background = new THREE.Color(0xffffff);
scene.add(new THREE.HemisphereLight(0xffffff, 0xd9d4e6, 1.6));
const sun = new THREE.DirectionalLight(0xffffff, 2.2);
// UE directional light: pitch -46, yaw 0 (shining along +X and down). fitSunShadow() later moves it (same
// direction) to look at the floor's centre.
sun.position.copy(toGL(-100 * Math.cos(46 * D2R), 0, 100 * Math.sin(46 * D2R)));
scene.add(sun);
scene.add(sun.target);
const fill = new THREE.PointLight(0xfffde3, 1.2, 0, 0);
fill.position.copy(toGL(130, 80, 550));
scene.add(fill);

// Shadows (the UE sun casts them): the floor (Plane8) receives; items, originals, floaters, shape-shifters and the
// globe cast (castShadows() in load). The white backdrop neither casts nor receives (unlit, its post flag intact).
// Soft (PCFSoft) on high, plain PCF on mid, none on low (js/layout-config.js tiers.*.shadows).
renderer.shadowMap.enabled = T.shadows !== 'off';
renderer.shadowMap.type = T.shadows === 'soft' ? THREE.PCFSoftShadowMap : THREE.PCFShadowMap;
sun.castShadow = renderer.shadowMap.enabled;
sun.shadow.mapSize.set(T.shadowMapSize, T.shadowMapSize);
sun.shadow.bias = LAYOUT.shadow.bias;
sun.shadow.normalBias = LAYOUT.shadow.normalBias;
sun.shadow.intensity = LAYOUT.shadow.intensity;
// Phones: the shadow map is redrawn every few frames only (LAYOUT.touch.shadowEvery; a lag of 1/60 s is not visible).
const shadowEvery = tier.touch ? Math.max(1, LAYOUT.touch.shadowEvery | 0 || 1) : 1;
if (shadowEvery > 1) renderer.shadowMap.autoUpdate = false;
let shadowTick = 0;
function castShadows(obj) { obj.traverse((m) => { if (m.isMesh) m.castShadow = true; }); }

const camera = new THREE.PerspectiveCamera(50, 1, 0.1, 200);
let ueAspect = 0.7072, ueYFov = 0.9307;
// The composition: the poster's camera fitted to this screen (js/layout.js), eased when the screen changes.
const composer = new Composer(camera);

// The look after the 3D render: fog, back blur (not on phones / low tier), colour grade, tone map, white backdrop.
// No scene.fog: the post does the fog from the depth buffer. Shadows are drawn in its scene pass.
// Computers with a fine screen (drawing at pixel ratio >= LAYOUT.desktop.msaaOffAtPixelRatio): no MSAA, the steps are
// too small to see there. Decided once at the start (the post's sample count is fixed when its targets are made).
const msaaOffAt = !tier.touch && LAYOUT.desktop?.msaaOffAtPixelRatio;
const post = createPost(renderer, scene, camera, {
  blur: !!T.blur, samples: msaaOffAt && renderer.getPixelRatio() >= msaaOffAt ? 0 : T.msaa,
});

// Glass-rim cards (style.css html.cards-glass; the default, ?cards=plain switches it off): how much of the glass this device draws (js/layout-config.js glass).
//   full = glass rim (refraction) + the usual card's blur in the middle, off = the usual card (phones, low tier).
const GL = LAYOUT.glass || {};
const glassCards = document.documentElement.classList.contains('cards-glass');
if (glassCards) {
  const lv = tier.touch ? (GL.touch || 'off') : ((GL.levels && GL.levels[tier.name]) || 'off');
  const plain = GL.refract === false || matchMedia('(prefers-reduced-transparency: reduce)').matches;
  document.documentElement.dataset.glass = plain ? 'off' : lv;
}
const glassLevel = () => document.documentElement.dataset.glass;
const glassCardEls = glassCards ? [...document.querySelectorAll('#content > .card')] : [];
let glassCss = null, glassCssKey = '';   // the cards' corner radius and the rim band (style.css --glass-band), CSS px
// Each frame: the cards on screen as drawing-buffer rectangles (y up) for js/post.js, so the refraction follows
// scrolling and the moving 3D.
function updateGlass() {
  if (!glassCards) return;
  const lv = glassLevel();
  if (lv !== 'full') { post.setGlass(null); return; }
  const cr = canvas.getBoundingClientRect();
  if (cr.width < 1 || cr.height < 1 || !glassCardEls.length) return;
  const buf = renderer.getDrawingBufferSize(glassBuf);
  const sx = buf.x / cr.width, sy = buf.y / cr.height;
  const key = `${lastW}x${lastH}`;
  if (!glassCss || key !== glassCssKey) {
    const cs = getComputedStyle(glassCardEls[0]);
    glassCss = { radius: parseFloat(cs.borderTopLeftRadius) || 0, band: parseFloat(cs.getPropertyValue('--glass-band')) || 16 };
    glassCssKey = key;
  }
  const rects = [];
  for (const el of glassCardEls) {
    const r = el.getBoundingClientRect();
    if (r.bottom <= cr.top || r.top >= cr.bottom || r.width < 1) continue;
    rects.push([(r.left - cr.left) * sx, (cr.bottom - r.bottom) * sy, (r.right - cr.left) * sx, (cr.bottom - r.top) * sy]);
    if (rects.length === 4) break;
  }
  post.setGlass(rects, {
    band: glassCss.band * sx, radius: glassCss.radius * sx,
    strength: GL.strength ?? 1, falloff: GL.falloff ?? 1.5,
    compress: Math.max(1, GL.reach > 0 ? GL.reach / Math.max(0.5, glassCss.band) : (GL.compress ?? 3)), flip: GL.flip ?? 1,
    split: (GL.split ?? 2) * sx, blur: (GL.centerBlur ?? 0) * sx, blurFrom: GL.blurFrom ?? 0.35,
  });
}
const glassBuf = new THREE.Vector2();

// ------------------------------------------------------------------ the world everything lives in
const world = {
  scene, camera, renderer, isPhone, tier, composer,
  clock: 0,               // video seconds since the start
  obstacles: [],          // hard circles (cm): the globe
  items: [],              // Item: the poster's floaters and the rain
  originals: [],          // FloorOriginal: the poster's own floor objects
  shapeShiftSpots: [],
  shifters: [],           // ShapeShifter, one per spot
  grass: null,
  crumbs: [],             // crumb bursts in flight (pooled InstancedMesh, see takeBurst)
  globe: { pivot: null, speed: C.globeDegreesPerSecond, baseSpeed: C.globeDegreesPerSecond, boost: 0 },
  softCounters: newSoftCounters(),   // UE BalancedJelly/Balloon: originals first, then floaters, then the rain

  // Replacement bookkeeping (UE names): who stands where, who is replaced by whom.
  spots: new Map(),       // floor occupant (Item / FloorOriginal) -> {x, y}: its place
  claims: new Map(),      // falling Item -> the occupant it will replace
  defaultSpots: [],       // the poster's places (floor originals + floaters); also the walkers' travel spots
  originalQueue: [],      // replaceable floor originals, in replacement order
  landedQueue: [],        // landed items, oldest first
  floorTarget: 0,         // how many things the floor keeps
  floorTargetUE: 0,       // what UE would keep (originals + floaters)
  floorTargetTier: 0,     // what this device keeps at most (js/layout-config.js tiers.*.floorTarget)
  awaited: new Set(),     // claimed victims this frame (they wait)
  space: null,
  clampedHeading: 0,

  tickers: [],
  onTick(fn) { world.tickers.push(fn); return fn; },
  itemHooks: [],
  onItem(fn) { world.itemHooks.push(fn); return fn; },
  resizeHooks: [],
  onResize(fn) { world.resizeHooks.push(fn); return fn; },
  render(dt) { if (!imagesBack) { updateGlass(); post.render(dt); } },   // (imagesBack: after a lost WebGL context)
  resize: null,
  shiftNames: [],
  // The models the shape-shifters show right now (before they exist: their starting meshes).
  modelsOnScreen() {
    if (!shiftersBuilt) return world.shiftNames;
    // (The lists used again here and below are written over in place and cut to size at the end: emptying one first
    // makes the browser allocate its storage again.)
    const a = shiftShown;
    let n = 0;
    for (const s of poppingShifters) a[n++] = s.currentModelName;   // web: popping after a tap, still shown
    for (const s of world.shifters) {
      a[n++] = s.currentModelName;
      if (s.pendingModel) a[n++] = s.pendingModel.name;   // the model it is about to turn into counts as shown
    }
    a.length = n;
    return a;
  },

  isSmall(sizeScale) { return sizeScale < Math.sqrt(C.sizeMin * C.sizeMax); },

  // IsInsideWalkArea: inside the (rotated) floor box, at least inset from its edge.
  insideFloor(x, y, inset) {
    const a = C.walkArea, yaw = a.yaw * D2R, c = Math.cos(yaw), s = Math.sin(yaw);
    const dx = x - a.x, dy = y - a.y;
    return Math.abs(dx * c + dy * s) <= a.ex - inset && Math.abs(-dx * s + dy * c) <= a.ey - inset;
  },
  // ClampToWalkArea (cpp:826-860): keeps a point on the floor box, inset by min(inset, 0.45 * the smaller half
  // size). Returns true when it had to move it; if a heading is given, the heading turned back inward is left in
  // world.clampedHeading.
  clampToFloor(p, inset, heading) {
    const a = C.walkArea, yaw = a.yaw * D2R, c = Math.cos(yaw), s = Math.sin(yaw);
    const dx = p.x - a.x, dy = p.y - a.y;
    let lx = dx * c + dy * s, ly = -dx * s + dy * c;
    const ins = Math.min(inset, 0.45 * Math.min(a.ex, a.ey));
    const ex = Math.max(1, a.ex - ins), ey = Math.max(1, a.ey - ins);
    let cx = 0, cy = 0;
    if (lx > ex) { lx = ex; cx = 1; } else if (lx < -ex) { lx = -ex; cx = -1; }
    if (ly > ey) { ly = ey; cy = 1; } else if (ly < -ey) { ly = -ey; cy = -1; }
    if (!cx && !cy) return false;
    p.x = a.x + lx * c - ly * s;
    p.y = a.y + lx * s + ly * c;
    if (typeof heading === 'number') {
      const hx = Math.cos(heading), hy = Math.sin(heading);
      let hl = hx * c + hy * s, hm = -hx * s + hy * c;
      if (cx > 0) hl = -Math.abs(hl); else if (cx < 0) hl = Math.abs(hl);
      if (cy > 0) hm = -Math.abs(hm); else if (cy < 0) hm = Math.abs(hm);
      world.clampedHeading = Math.atan2(hl * s + hm * c, hl * c - hm * s);
    }
    return true;
  },
  // PushOutOfObstacles (cpp:862-876): out of the globe's circle by its foot radius.
  pushOut(p, halfFoot) {
    for (const o of world.obstacles) {
      const dx = p.x - o.x, dy = p.y - o.y, safe = o.r + halfFoot, d = hypot2(dx, dy);
      if (d < safe) {
        if (d > 1) { p.x = o.x + dx / d * safe; p.y = o.y + dy / d * safe; } else { p.x = o.x + safe; p.y = o.y; }
      }
    }
  },
  onLanded(item) { handleLanding(item); },
  // Pop burst, in the thing's own colour. Web (user, 2026-12-12): like a firework — many small, light grains
  // thrown out evenly in every direction, slowing in the air, barely falling, shrinking away (UE InitBurst threw
  // fewer, bigger grains mostly up).
  // One pooled InstancedMesh per burst (one draw call, nothing allocated): see takeBurst() / tickCrumbs().
  spawnCrumbs(x, y, z, size, material) {
    const k = clamp(size / 30, 0.5, 2);
    const b = takeBurst(material);
    const P = b.parts, n = b.mesh.count;
    b.age = 0; b.life = 0;
    const a0 = rand(0, 2 * Math.PI);
    for (let i = 0; i < n; i++) {
      // Even directions over the whole sphere (a golden-angle spiral, a little jitter): a round firework shell.
      const u = 1 - 2 * (i + 0.5) / n + rand(-0.4, 0.4) / n;
      const ring = Math.sqrt(Math.max(0, 1 - u * u)), ang = a0 + i * 2.39996 + rand(-0.15, 0.15);
      const dx = ring * Math.cos(ang), dy = ring * Math.sin(ang), dz = u;
      const sp = rand(700, 900) * k, life = rand(0.16, 0.24), o = i * CRUMB_F;   // gone in about 0.4 s (user: すぐ消えて)
      P[o] = x + dx * size * 0.2; P[o + 1] = y + dy * size * 0.2; P[o + 2] = z + dz * size * 0.2;
      P[o + 3] = dx * sp; P[o + 4] = dy * sp; P[o + 5] = dz * sp;
      P[o + 6] = rand(1.2, 2.2) * k / 100;   // scale (m): small grains (about half of UE's 1.8-4.5)
      P[o + 7] = life;
      if (life > b.life) b.life = life;
    }
    world.crumbs.push(b);
  },
};
const shiftShown = [];
let shiftersBuilt = false;      // web: after load() built them (a tap can pop them all)
const crumbGeo = new THREE.IcosahedronGeometry(1, 1);

// Crumb bursts: a pool of InstancedMesh (one per burst in flight), each with its own plain material that takes on
// the popped thing's colour and textures. At most four shader variants ever exist (colour / emissive texture or not).
const CRUMB_F = 8;                      // floats per grain: x, y, z, vx, vy, vz (cm, cm/s), scale (m), life (s)
const burstPool = [];
const _cm = new THREE.Matrix4();
function takeBurst(src) {
  let b = burstPool.pop();
  if (!b) {
    const n = Math.max(1, C.popParticles);
    const mat = new THREE.MeshStandardMaterial({ color: 0xff8fb8, roughness: 0.6 });
    const mesh = new THREE.InstancedMesh(crumbGeo, mat, n);
    mesh.instanceMatrix.setUsage(THREE.DynamicDrawUsage);
    mesh.frustumCulled = false;         // the grains fly about: no single bounding sphere fits
    scene.add(mesh);
    b = { mesh, mat, parts: new Float32Array(n * CRUMB_F), age: 0, life: 0, variant: 0 };
  }
  const m = b.mat;
  m.color.set(0xff8fb8); m.map = null; m.roughness = 0.6; m.metalness = 0;
  m.emissive.set(0x000000); m.emissiveIntensity = 1; m.emissiveMap = null;
  if (src) {
    if (src.color) m.color.copy(src.color);
    if (src.map) m.map = src.map;
    if (typeof src.roughness === 'number') m.roughness = src.roughness;
    if (typeof src.metalness === 'number') m.metalness = src.metalness;
    if (src.emissive) {
      m.emissive.copy(src.emissive);
      m.emissiveIntensity = src.emissiveIntensity ?? 1;
      if (src.emissiveMap) m.emissiveMap = src.emissiveMap;
    }
  }
  // Switch shader variant only when needed (three.js picks the variant on needsUpdate, not from the maps alone).
  const variant = (m.map ? 1 : 0) + (m.emissiveMap ? 2 : 0);
  if (b.variant !== variant) { b.variant = variant; m.needsUpdate = true; }
  b.mesh.count = b.parts.length / CRUMB_F;
  b.mesh.visible = true;
  return b;
}

// Crumbs fly (item time) like firework sparks: air drag slows them (CRUMB_DRAG), they barely fall (CRUMB_GRAVITY,
// never below the floor) and shrink away; a finished burst goes back to the pool.
const CRUMB_DRAG = 12;                  // 1/s (strong: the burst opens at once, then they shrink away)
const CRUMB_GRAVITY = 60;               // cm/s² (was 500: light grains)
function tickCrumbs(itemDt) {
  const list = world.crumbs;
  for (let i = list.length - 1; i >= 0; i--) {
    const b = list[i], P = b.parts, n = b.mesh.count;
    b.age += itemDt;
    const t = b.age;
    for (let j = 0; j < n; j++) {
      const o = j * CRUMB_F;
      const s = P[o + 6] * Math.sqrt(Math.max(0, 1 - t / P[o + 7]));
      const go = (1 - Math.exp(-CRUMB_DRAG * t)) / CRUMB_DRAG;   // distance factor with drag
      const z = Math.max(C.groundZ, P[o + 2] + P[o + 5] * go - 0.5 * CRUMB_GRAVITY * t * t);
      _cm.makeScale(s, s, s).setPosition((P[o] + P[o + 3] * go) / 100, z / 100, (P[o + 1] + P[o + 4] * go) / 100);
      b.mesh.setMatrixAt(j, _cm);
    }
    b.mesh.instanceMatrix.needsUpdate = true;
    if (t >= b.life) {
      b.mesh.visible = false;
      b.mat.map = null;                 // let go of the popped thing's textures (variant is kept in b.variant)
      b.mat.emissiveMap = null;
      list.splice(i, 1);
      burstPool.push(b);
    }
  }
}
world.space = new Space(world);
const space = world.space;

// ------------------------------------------------------------------ loading
const draco = new DRACOLoader().setDecoderPath(C.dracoPath);
draco.preload();                       // fetch the decoder now, alongside scene.glb (not after it)
const loader = new GLTFLoader().setDRACOLoader(draco);
const ASSETS = C.assets;
// The 3D shapes and their colour images: the fine set (assets_web/fine, before the 2026-12-12 slimming) on strong
// computers (tiers.*.fineAssets), the light set everywhere else. The JSON files are shared by both.
// If the fine set is missing on the server (only part of the site uploaded), load() falls back to the light set.
// Phones and tablets (2026-12-13): the phone set (assets_web/phone: a quarter of the triangles, same names and images).
let MESHES = T.fineAssets ? `${ASSETS}/fine` : (tier.touch && LAYOUT.touch.phoneAssets ? `${ASSETS}/phone` : ASSETS);
let models = [];                // { name, extent, origin, scale, allow..., template, images, loading, failed, lastUsed }
const modelByName = new Map();
let floaters = [];              // the poster's floating objects, waiting for the start: { entry, node, ... }
let staticNames = [];           // meshes that stay in the scene for good (grass, globe, backdrops)
const grassThings = [];         // web: the grass clumps, which a tap can pop ({ kind: 'grass', node, popping })
let loadingCount = 0;
let started = false;

async function fetchJSON(url) {
  const r = await fetch(url);
  if (!r.ok) throw new Error(`${url}: ${r.status}`);
  return r.json();
}

// ------------------------------------------------------------------ loading in small pieces
// What is prepared while loading (the scene, each model that arrives later: images and shapes sent to the GPU,
// shaders) is done in pieces with a pause between them, so the page never stops answering scroll and taps and the
// cover's globe keeps turning. `await breathe()` goes between two pieces: it pauses only when the pieces since the
// last pause took PIECE_MS together, so the whole load takes hardly longer. Behind the cover a pause is one turn of
// the browser's task queue; after the start it lasts until the next frame (FRAME_MS of this work a frame at most,
// plus the piece that runs over). A hidden tab does not pause (nobody sees it, and its timers are slowed down).
const PIECE_MS = 8, FRAME_MS = 3;
let pieceAt = performance.now();             // when the pieces running now began
const taskTurn = typeof scheduler !== 'undefined' && scheduler.yield ? () => scheduler.yield() : (() => {
  const ch = new MessageChannel(), waiting = [];
  ch.port1.onmessage = () => waiting.shift()();
  return () => new Promise((r) => { waiting.push(r); ch.port2.postMessage(0); });
})();
const turnWaiters = [];                      // after the start: pieces waiting for the next frame
let turnTimer = 0, turnFresh = false;        // turnFresh: a frame has begun and none of its time is used yet
// From frame(), or from the timer when the next frame is long in coming (slow frames: the models must not wait
// for them).
function giveTurn() {
  turnFresh = true;
  if (!turnWaiters.length) return;
  clearTimeout(turnTimer);
  turnTimer = 0;
  for (const go of turnWaiters.splice(0)) go();
}
function nextTurn() {
  if (!started) return taskTurn().then(() => { pieceAt = performance.now(); });
  return new Promise((r) => {
    turnWaiters.push(r);
    if (!turnTimer) turnTimer = setTimeout(giveTurn, 34);
  });
}
async function breathe() {
  // (A loop: several loads share one frame's time; the ones that find it used up wait for the next frame.)
  for (;;) {
    // The first piece after a frame starts the count (the frame's own work is not counted in).
    if (turnFresh) { turnFresh = false; pieceAt = performance.now(); }
    if (document.hidden || performance.now() - pieceAt < (started ? FRAME_MS : PIECE_MS)) return;
    await nextTurn();
  }
}

async function load() {
  const [info, orig, gltf] = await Promise.all([
    fetchJSON(`${ASSETS}/export_info.json`),
    fetchJSON(`${ASSETS}/originals.json`),
    loader.loadAsync(`${MESHES}/scene.glb`).catch((err) => {
      if (MESHES === ASSETS) throw err;
      console.warn(`${MESHES} scene failed, using the light set`, err);
      MESHES = ASSETS;
      return loader.loadAsync(`${MESHES}/scene.glb`);
    }),
  ]);
  const root = gltf.scene;
  await breathe();              // (the loader has just run for a while; from here on, a pause between the steps)
  // Its images, before anything here moves or drops a node (freed after the first frame: freeSceneImages()).
  sceneImages = { url: `${MESHES}/scene.glb`, list: texturesIn(root) };
  // Lights come from our own setup; the exported ones use Unreal's physical units.
  const drop = [];
  root.traverse((o) => { if (o.isLight) drop.push(o); });
  drop.forEach((o) => o.parent.remove(o));
  // Unlit surfaces (the white backdrop) stay pure white, untouched by tone mapping, as in the poster.
  root.traverse((o) => {
    if (o.isMesh && o.material && o.material.isMeshBasicMaterial) {
      o.material.toneMapped = false;
      if (!o.material.map) o.material.color.set(0xffffff);
    }
  });
  scene.add(root);
  root.updateMatrixWorld(true);
  await breathe();
  // The white backdrop stays exactly #ffffff through the post (fog, grade and tone map leave it alone).
  const backdrop = root.getObjectByName('Plane2');
  if (backdrop) markPureWhite(backdrop);
  // The floor receives the sun's shadow (nothing else does: no self-shadow speckle on the clay).
  const floorNode = root.getObjectByName('Plane8');
  if (floorNode) floorNode.traverse((m) => { if (m.isMesh) m.receiveShadow = true; });
  // The rainbow road is a picture on a flat plane seen at a slant: anisotropic filtering keeps its lines sharp
  // (its texture comes from the UE source at 1024 / 2048 px, 2026-12-13).
  const maxAniso = renderer.capabilities.getMaxAnisotropy();
  root.traverse((o) => {
    if (o.isMesh && o.material && o.material.name === 'Bitworld3_Mat_Inst' && o.material.map) {
      o.material.map.anisotropy = maxAniso;
      o.material.map.needsUpdate = true;
    }
  });

  await breathe();
  // Camera: the poster's fixed camera.
  const cam = gltf.cameras[0];
  if (cam) {
    cam.updateMatrixWorld(true);
    cam.matrixWorld.decompose(camera.position, camera.quaternion, new THREE.Vector3());
    ueYFov = (cam.fov || ueYFov / D2R) * D2R;
  }
  // The poster's frame shape comes from originals.json (the UE CineCamera), NOT from the glTF camera: the slimmed
  // scene.glb stores a 16:9 aspectRatio there, which would widen the view on every screen narrower than 16:9.
  if (orig.camera && orig.camera.aspect > 0) ueAspect = orig.camera.aspect;
  camera.updateMatrixWorld(true);
  post.config.ueAspect = ueAspect;
  post.config.ueFovY = ueYFov;
  // The composer fits this camera to every screen (same direction and FOV as the poster at the poster's shape).
  composer.setBase(camera.position, camera.quaternion, ueYFov, ueAspect);

  models = info.models.map((m) => ({
    name: m.name, scale: m.scale, extent: m.bounds_extent, origin: m.bounds_origin,
    allowBounce: m.allow_bounce, allowWalk: m.allow_walk, allowFlutter: m.allow_flutter,
    template: null, images: null, loading: null, failed: false, lastUsed: 0,
  }));
  for (const m of models) modelByName.set(m.name, m);

  // The poster's objects, sorted as UE's CollectOriginals does (tools/make_originals.py).
  const nodeByName = new Map(root.children.map((n) => [n.name, n]));
  const box = new THREE.Box3(), ctr = new THREE.Vector3();
  const floorList = [];
  for (const a of orig.actors) {
    const node = nodeByName.get(a.label);
    if (!node) continue;
    switch (a.category) {
      case 'globe': {
        box.setFromObject(node);
        box.getCenter(ctr);
        const pivot = new THREE.Group();
        pivot.position.copy(ctr);
        scene.add(pivot);
        pivot.attach(node);
        castShadows(node);
        world.globe.pivot = pivot;
        world.obstacles.push({ x: a.center[0], y: a.center[1], r: a.obstacle_r });
        staticNames.push(a.mesh);
        break;
      }
      case 'floor':
        castShadows(node);
        floorList.push(new FloorOriginal(world, node, a));
        break;
      case 'floater':
        castShadows(node);
        floaters.push({ entry: a, node });
        break;
      case 'shifter': {
        castShadows(node);              // before the ShapeShifter clones it
        const ext = a.ext;
        const r = a.foot_radius;
        world.shapeShiftSpots.push({
          kind: 'shift', uid: newUid(), name: a.mesh, label: a.label, actor: a.name, node,
          x: a.foot[0], y: a.foot[1], fx: a.foot[0], fy: a.foot[1],
          r, sepR: Math.max(r, ext[0], ext[1]), order: a.shift_order,   // sepR: replaced by the shifter's circle
          shifter: null,
        });
        break;
      }
      case 'grass':
        // Web: grass stays where it is, but a tap makes it pop (tapThings below).
        if (a.mesh) staticNames.push(a.mesh);
        grassThings.push({ kind: 'grass', node, mesh: a.mesh, popping: false });
        break;
      default:
        if (a.mesh) staticNames.push(a.mesh);    // backdrops: stay as they are
        break;
    }
  }
  await breathe();
  world.shapeShiftSpots.sort((p, q) => p.order - q.order);
  world.shiftNames = world.shapeShiftSpots.map((s) => s.name);

  // Floor originals: all replaceable (the level's switches are all on), in UE's seeded queue order. Their softness
  // is dealt first, in that same (shuffled) order (UE AttachJiggle), before the floaters and the rain.
  floorList.sort((p, q) => p.data.queue_order - q.data.queue_order);
  floaters.sort((p, q) => p.entry.drop_order - q.entry.drop_order);
  world.floorTargetUE = floorList.length + floaters.length;   // UE FloorTarget = originals + floaters (37 here)
  // This device's floor count (js/layout-config.js: high 37 = UE, low and every touch device 25 = the user's choice).
  // Chosen once here: the start's layout is built from it.
  world.floorTargetTier = Math.max(1, Math.round(T.floorTarget));
  if (C.keepFloorCount && world.floorTargetUE > world.floorTargetTier) {
    // Web (phones, lower tiers): fewer things on the floor from the start. The extras are left out before anything
    // is shown, shared between the floor originals (the first ones UE would replace, in queue order) and the
    // floaters (the last to drop), so both the poster's floor and the start's drop keep most of their look.
    const cut = world.floorTargetUE - world.floorTargetTier;
    const cutOrig = Math.min(floorList.length, Math.round(cut * floorList.length / world.floorTargetUE));
    const cutFloat = Math.min(floaters.length, cut - cutOrig);
    const leaveOut = (node) => {
      node.visible = false;
      node.removeFromParent();
      node.traverse((m) => { if (m.isMesh && m.geometry) m.geometry.dispose(); });
    };
    for (const o of floorList.splice(0, cutOrig)) leaveOut(o.node);
    for (const f of floaters.splice(floaters.length - cutFloat, cutFloat)) leaveOut(f.node);
  }
  for (const o of floorList) {
    o.attachSoft(world.softCounters);
    world.originals.push(o);
    world.originalQueue.push(o);
    const spot = { x: o.home.x, y: o.home.y };
    world.spots.set(o, spot);
    world.defaultSpots.push({ x: spot.x, y: spot.y });
  }
  for (const o of world.originals) o.updatePose(0);
  await breathe();

  // Shape-shifters (変身): one per spot. UE sorts them by actor name for the staggered first change
  // (interval x (k+1) / N = 1.67, 3.33, 5 s). They only turn into models the loader already has.
  const bySpotName = [...world.shapeShiftSpots].sort((p, q) => (p.actor < q.actor ? -1 : p.actor > q.actor ? 1 : 0));
  const interval = Math.max(0.5, SHIFT.interval);
  bySpotName.forEach((spot, k) => makeShifter(spot, interval * (k + 1) / bySpotName.length));
  shiftersBuilt = true;
  await breathe();

  // Grass sway (after every other material change: it chains onto the materials it clones).
  world.grass = setupGrass(root, {});
  await breathe();

  // Framing points for the composition (js/layout.js): the walk area's corners on the floor, the globe's box and
  // the box of every object standing there (originals, shape-shift spots), all corners.
  const wa = C.walkArea, wyaw = wa.yaw * D2R, wc = Math.cos(wyaw), ws = Math.sin(wyaw);
  const frame = { floor: [], globe: [], originals: [] };
  const shadowFit = [];
  const lift = LAYOUT.shadow.liftCm;
  for (const [lx, ly] of [[1, 1], [1, -1], [-1, 1], [-1, -1]]) {
    const x = wa.x + lx * wa.ex * wc - ly * wa.ey * ws, y = wa.y + lx * wa.ex * ws + ly * wa.ey * wc;
    frame.floor.push(toGL(x, y, C.groundZ));
    shadowFit.push(toGL(x, y, C.groundZ), toGL(x, y, C.groundZ + lift));
  }
  const fb = new THREE.Box3();
  const addBox = (obj, out) => {
    fb.setFromObject(obj, true);      // precise (from the vertices; once, at load)
    if (fb.isEmpty()) return;
    for (let i = 0; i < 8; i++) {
      out.push(new THREE.Vector3(i & 1 ? fb.max.x : fb.min.x, i & 2 ? fb.max.y : fb.min.y, i & 4 ? fb.max.z : fb.min.z));
    }
  };
  for (const o of world.originals) { addBox(o.node, frame.originals); await breathe(); }
  for (const sh of world.shifters) addBox(sh.root, frame.originals);
  // The edge guard also keeps the originals' wander reach on screen: each box grown sideways (UE X/Y = GL x/z) by
  // how far it may walk from home (CONFIG.originalWanderRadius x LAYOUT.originalsReach).
  const reach = Math.max(0, LAYOUT.originalsReach ?? 1) * C.originalWanderRadius / 100;   // m
  if (reach > 0) {
    frame.reach = [];
    for (const o of world.originals) {
      fb.setFromObject(o.node, true);
      if (fb.isEmpty()) continue;
      fb.min.x -= reach; fb.max.x += reach; fb.min.z -= reach; fb.max.z += reach;
      for (let i = 0; i < 8; i++) {
        frame.reach.push(new THREE.Vector3(i & 1 ? fb.max.x : fb.min.x, i & 2 ? fb.max.y : fb.min.y, i & 4 ? fb.max.z : fb.min.z));
      }
      await breathe();
    }
  }
  if (world.globe.pivot) { addBox(world.globe.pivot, frame.globe); addBox(world.globe.pivot, shadowFit); }
  await breathe();
  frame.picture = picturePoints(root);   // web: where the picture really is (the road's drawn parts), for the cards
  await breathe();
  composer.setFramePoints(frame);
  // The sun's shadow camera hugs the walk area and the globe (fixed: neither moves).
  fitSunShadow(sun, shadowFit);

  ensurePool();
}

// The shape-shifters' choices right now: loaded target models that nothing else shows (UE pool + bUniqueModels).
const shiftTargets = new Set(SHIFT.targetNames);
const shiftList = [];
function shiftChoices() {
  const onScreen = gatherOnScreen();
  let n = 0;
  for (const m of models) if (m.template && !m.failed && shiftTargets.has(m.name) && !onScreen.has(m.name)) shiftList[n++] = m;
  shiftList.length = n;
  return shiftList;
}

// A shape-shifter at its spot (at the start, and again after a tap popped it).
function makeShifter(spot, phaseOffset) {
  const sh = new ShapeShifter({
    node: spot.node, scene, toGL, modelName: spot.name,
    candidates: shiftChoices,
    targetNames: SHIFT.targetNames, interval: Math.max(0.5, SHIFT.interval), phaseOffset,
    onChange: (name) => { const m = modelByName.get(name); if (m) m.lastUsed = world.clock + 1; },
  });
  spot.shifter = sh;
  spot.sepR = Math.max(spot.r, sh.circle.r);
  world.shifters.push(sh);
  return sh;
}

// Web (2026-12-13): points where the picture is actually drawn, for putting the first card right under it: the
// rainbow road's opaque parts (a 48 x 48 sample of its texture's alpha, mapped onto its plane through the UVs) and the
// globe. The poster's objects stand on the road, so the road and the globe give the picture's lowest point.
function picturePoints(root) {
  const out = [];
  const N = 48;
  root.traverse((o) => {
    if (!o.isMesh || !o.material || o.material.name !== 'Bitworld3_Mat_Inst' || !o.material.map) return;
    const img = o.material.map.image;
    let data = null;
    try {
      const cv = document.createElement('canvas');
      cv.width = N; cv.height = N;
      const g = cv.getContext('2d', { willReadFrequently: true });
      g.drawImage(img, 0, 0, N, N);
      data = g.getImageData(0, 0, N, N).data;
    } catch (e) { data = null; }
    const geo = o.geometry, pos = geo.attributes.position, uv = geo.attributes.uv;
    if (!pos || !uv) return;
    const idx = geo.index ? geo.index.array : [...Array(pos.count).keys()];
    o.updateWorldMatrix(true, false);
    const cutoff = (o.material.alphaTest || 0.33) * 255;
    for (let j = 0; j < N; j++) {
      for (let i = 0; i < N; i++) {
        if (data && data[(j * N + i) * 4 + 3] < cutoff) continue;
        const u = (i + 0.5) / N, v = (j + 0.5) / N;   // glTF UVs: (0, 0) = the image's top left (flipY false)
        for (let t = 0; t < idx.length; t += 3) {
          const a = idx[t], b = idx[t + 1], c = idx[t + 2];
          const ax = uv.getX(a), ay = uv.getY(a), bx = uv.getX(b), by = uv.getY(b), cx = uv.getX(c), cy = uv.getY(c);
          const d = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy);
          if (Math.abs(d) < 1e-12) continue;
          const wa = ((by - cy) * (u - cx) + (cx - bx) * (v - cy)) / d;
          const wb = ((cy - ay) * (u - cx) + (ax - cx) * (v - cy)) / d;
          const wc = 1 - wa - wb;
          if (wa < -1e-6 || wb < -1e-6 || wc < -1e-6) continue;
          const p = new THREE.Vector3(
            pos.getX(a) * wa + pos.getX(b) * wb + pos.getX(c) * wc,
            pos.getY(a) * wa + pos.getY(b) * wb + pos.getY(c) * wc,
            pos.getZ(a) * wa + pos.getZ(b) * wb + pos.getZ(c) * wc,
          ).applyMatrix4(o.matrixWorld);
          out.push(p);
          break;
        }
      }
    }
  });
  if (world.globe.pivot) {
    const gb = new THREE.Box3().setFromObject(world.globe.pivot, true);
    if (!gb.isEmpty()) for (let i = 0; i < 8; i++) {
      out.push(new THREE.Vector3(i & 1 ? gb.max.x : gb.min.x, i & 2 ? gb.max.y : gb.min.y, i & 4 ? gb.max.z : gb.min.z));
    }
  }
  return out;
}

// Behind the cover, the scene goes to the GPU in pieces (not all in its first frame, which froze the page for a
// moment): the shaders compile aside (post.warm), then its images go a few at a time, then its shapes a few objects
// at a time (post.drawHidden() draws only the objects switched on, into one hidden pixel: three.js sends what they
// need and uses each shader for the first time). Nothing is moved or shown by this; the first whole frame
// (world.render(0) after it) draws everything as before, and has little left to send.
// The GPU takes in what is sent (images above all) more slowly than the page can send it, and the page is held, for
// all that is waiting there, the next time three.js asks the GPU something (it does at a shader's first use): that
// was the freeze. So after each piece gl.getError() asks at once: the page is held for that piece only.
// The models that arrive meanwhile send nothing until the shaders have compiled (shadersIn): sending an image while
// they compile can hold the page until they are done.
let shadersDone = null;
const shadersIn = new Promise((r) => { shadersDone = r; });
async function prepareScene() {
  await post.warm();
  shadersDone();
  const gl = renderer.getContext();
  const meshes = [], images = new Set();
  scene.traverseVisible((o) => {
    if (!o.isMesh) return;
    meshes.push(o);
    for (const mat of Array.isArray(o.material) ? o.material : [o.material]) {
      if (!mat) continue;
      for (const k in mat) { const v = mat[k]; if (v && v.isTexture) images.add(v); }
    }
  });
  // The images, the biggest first (measured in Chrome: the GPU takes them in faster in this order, 0.08 s less for
  // the scene, than in the scene's own order), as many a piece as take about 4 ms (measured as it goes; asking
  // after every small image costs more than it saves).
  const sizeOf = (t) => (t.image && t.image.width ? t.image.width * t.image.height : 0);
  const list = [...images].sort((p, q) => sizeOf(q) - sizeOf(p));
  for (let i = 0, n = 1; i < list.length;) {
    await breathe();
    const t0 = performance.now(), end = Math.min(list.length, i + n);
    while (i < end) renderer.initTexture(list[i++]);
    gl.getError();
    n = clamp(Math.round(n * 4 / Math.max(0.25, performance.now() - t0)), 1, 16);
  }
  // The shapes, in pieces of about 4 ms too. An object is switched off through its layers (its children are still
  // looked at), and only inside a piece: between the pieces all are as they were.
  const masks = meshes.map((o) => o.layers.mask);
  const shadowAuto = renderer.shadowMap.autoUpdate;
  for (let i = 0, n = 4; i < meshes.length;) {
    await breathe();
    const t0 = performance.now(), end = Math.min(meshes.length, i + n);
    try {
      renderer.shadowMap.autoUpdate = false;     // (the shadow map is drawn by the first whole frame)
      for (let j = 0; j < meshes.length; j++) if (j < i || j >= end) meshes[j].layers.mask = 0;
      post.drawHidden();
      gl.getError();
    } finally {
      for (let j = 0; j < meshes.length; j++) meshes[j].layers.mask = masks[j];
      renderer.shadowMap.autoUpdate = shadowAuto;
    }
    i = end;
    n = clamp(Math.round(n * 4 / Math.max(0.25, performance.now() - t0)), 1, 16);
  }
}

// ------------------------------------------------------------------ decoded images: freed once they are on the GPU
// The loader decodes every image of a file into an ImageBitmap, which three.js needs only to send it to the GPU
// (width x height x 4 bytes each). That copy is closed once every texture showing it is there. Nothing sends a
// texture a second time: none is changed after its first upload, material clones share the GPU copy, and an unloaded
// model is loaded anew from its file. The one exception is a lost WebGL context (restoreImages() below).
const freedImages = new WeakMap();            // texture.source whose ImageBitmap is closed -> its bytes
const imageStats = { freed: 0, bytes: 0 };    // closed right now, for checking (window.__posterRain.images)
let sceneImages = null;                       // { url, list }: scene.glb's textures in the loader's order
// Phones and tablets keep the copies: a page left in the background there often loses its WebGL context, and with
// the copies the picture is back in the next frame with no file read again (they cost 24 MB for the phone scene).
const keepImages = tier.touch;

// Every texture under root, in the loader's order (the same for every load of the same file).
function texturesIn(root) {
  const set = new Set();
  root.traverse((o) => {
    if (!o.isMesh) return;
    for (const mat of Array.isArray(o.material) ? o.material : [o.material]) {
      if (!mat) continue;
      for (const k in mat) { const v = mat[k]; if (v && v.isTexture) set.add(v); }
    }
  });
  return [...set];
}

// True when three.js has sent this texture's image to the GPU (three r170's own notes; if another three.js keeps
// them differently this is false and nothing is freed).
function onGpu(t) {
  const p = renderer.properties.get(t);
  return !!p.__webglTexture && p.__version === t.version && renderer.properties.get(t.source).__version === t.source.version;
}

// Closes the decoded copies of these textures (null entries are skipped). Only an ImageBitmap, and only when every
// texture here that shares it is on the GPU.
function freeImages(textures) {
  if (keepImages || typeof ImageBitmap === 'undefined' || renderer.getContext().isContextLost()) return;
  const waiting = new Set();                  // images some texture has not sent yet
  for (const t of textures) if (t && !onGpu(t)) waiting.add(t.source);
  for (const t of textures) {
    if (!t) continue;
    const s = t.source, img = s.data;
    if (waiting.has(s) || freedImages.has(s) || !(img instanceof ImageBitmap)) continue;
    const bytes = img.width * img.height * 4;
    imageStats.freed++; imageStats.bytes += bytes;
    img.close();
    freedImages.set(s, bytes);
  }
}

// The scene's images, after its first frame has sent them. What is not on the GPU by then (left-out objects, old
// browsers' <img>) keeps its copy as before and is let go of here.
function freeSceneImages() {
  if (!sceneImages) return;
  freeImages(sceneImages.list);
  sceneImages.list = sceneImages.list.map((t) => (t && freedImages.has(t.source) ? t : null));
}

// A lost WebGL context comes back empty, and three.js then sends every image again: the closed ones are decoded once
// more from their files first (started the moment the context is lost). Nothing is drawn until they are back
// (world.render), and after the next frame they are closed again (frame()).
// The files are read from the browser's own store (no network, however old its copy is). One that cannot be read
// (the store no longer has it and the network is down) is tried again every few seconds, and the picture waits for
// it: an image that is not back would be drawn black, and stay black.
let imagesBack = null;                        // while set: closed images are being decoded again
let imagesRefree = false;
async function reloadImages(url, list, fromStore) {
  if (!list.some((t) => t && freedImages.has(t.source))) return;
  const stop = new AbortController();
  let timer = 0;
  // A request that hangs counts as failed: 20 s with nothing arriving (a slow one that keeps arriving goes on).
  const arriving = () => { clearTimeout(timer); timer = setTimeout(() => stop.abort(), 20000); };
  let gltf;
  try {
    arriving();
    const res = await fetch(url, { cache: fromStore ? 'force-cache' : 'default', signal: stop.signal });
    if (!res.ok) throw new Error(`${url}: ${res.status}`);
    const parts = [];
    for (const reader = res.body.getReader(); ;) {
      const { done, value } = await reader.read();
      if (done) break;
      parts.push(value);
      arriving();
    }
    gltf = await loader.parseAsync(await new Blob(parts).arrayBuffer(), THREE.LoaderUtils.extractUrlBase(url));
  } finally { clearTimeout(timer); }
  const fresh = texturesIn(gltf.scene);
  // (A file that has changed on the server meanwhile: no later try would help, its images stay dark.)
  if (fresh.length !== list.length) { console.warn('images after a lost context: not the file it was', url); return; }
  for (let i = 0; i < list.length; i++) {
    const s = list[i] && list[i].source;
    if (!s || !freedImages.has(s)) continue;
    s.data = fresh[i].source.data;
    imageStats.freed--; imageStats.bytes -= freedImages.get(s);
    freedImages.delete(s);
  }
}
function restoreImages() {
  const jobs = [];                            // the scene first, then the models, a few files at a time
  if (sceneImages) jobs.push([sceneImages.url, sceneImages.list]);
  for (const m of models) if (m.images) jobs.push([`${MESHES}/models/${m.name}.glb`, m.images]);
  const work = async () => {
    for (let j = jobs.shift(); j; j = jobs.shift()) {
      // Until it is read: from the store first, then by turns the usual way (which may ask the server) and the store.
      for (let tries = 0; ; tries++) {
        try { await reloadImages(j[0], j[1], tries % 2 === 0); break; } catch (err) {
          if (!tries) console.warn('images after a lost context, trying again', j[0], err);
          await new Promise((r) => { setTimeout(r, 3000); });
        }
      }
    }
  };
  return Promise.all(Array.from({ length: Math.max(1, C.maxLoads) }, work));
}
canvas.addEventListener('webglcontextlost', () => {
  const p = imagesBack = restoreImages().then(() => { if (imagesBack === p) imagesBack = null; });
});
canvas.addEventListener('webglcontextrestored', () => { Promise.resolve(imagesBack).then(() => { imagesRefree = true; }); });

// ------------------------------------------------------------------ models: a small ready pool, loaded on demand
function loadModel(m) {
  if (m.template || m.loading || m.failed) return m.loading;
  loadingCount++;
  m.loading = loader.loadAsync(`${MESHES}/models/${m.name}.glb`)
    .then(async (g) => {
      const template = g.scene;
      castShadows(template);                       // its clones (rain, shape-shifts) cast too
      // Send its images to the GPU now, not in the frame it first appears (a small hitch then): one at a time, with
      // a pause when due (breathe: after the start, a few ms of this a frame). Its shaders too (nearly always ones
      // the scene has already; a new kind compiles aside). The model counts as loaded only when all is there.
      const images = texturesIn(template);
      await shadersIn;                             // (see prepareScene)
      for (const t of images) {
        await breathe();
        renderer.initTexture(t);
      }
      await breathe();
      if (!renderer.getContext().isContextLost()) await post.warm(template).catch(() => {});
      m.template = template;
      m.images = images;
      freeImages(m.images);                        // the decoded copies can go
    })
    .catch((err) => { m.failed = true; console.warn('model failed', m.name, err); })
    .finally(() => { loadingCount--; m.loading = null; ensurePool(); });
  return m.loading;
}

// Free the GPU memory of a model nobody shows.
function unloadModel(m) {
  if (!m.template) return;
  // A crumb burst in flight may still show its image, and a freed image cannot be sent to the GPU again: next time.
  if (m.images) for (const b of world.crumbs) if (m.images.includes(b.mat.map) || m.images.includes(b.mat.emissiveMap)) return;
  m.template.traverse((o) => {
    if (!o.isMesh) return;
    if (o.geometry) o.geometry.dispose();
    const mats = Array.isArray(o.material) ? o.material : [o.material];
    for (const mat of mats) {
      if (!mat) continue;
      for (const k in mat) { const v = mat[k]; if (v && v.isTexture) v.dispose(); }
      mat.dispose();
    }
  });
  m.template = null;
  // (The checking numbers count what is closed right now: this model's images are gone.)
  if (m.images) for (const t of m.images) {
    if (!freedImages.has(t.source)) continue;
    imageStats.freed--; imageStats.bytes -= freedImages.get(t.source);
    freedImages.delete(t.source);
  }
  m.images = null;
}

// Keeps about CONFIG.poolSize models loaded that could fall right now, plus CONFIG.shiftReserve shape-shift targets
// (so the shifters always have something to turn into, as in UE where all 45 are there); frees the oldest unused
// extras.
const idleModels = [];
function ensurePool() {
  if (!models.length) return;
  const onScreen = gatherOnScreen();
  let ready = 0, shiftReady = 0, shiftLoading = 0;
  for (const m of models) {
    if (onScreen.has(m.name)) continue;
    if (m.template) { ready++; if (shiftTargets.has(m.name)) shiftReady++; }
    else if (m.loading && shiftTargets.has(m.name)) shiftLoading++;
  }
  // The shape-shift reserve first (these do not count against the rain's pool).
  if (shiftReady + shiftLoading < C.shiftReserve && loadingCount < C.maxLoads) {
    const cands = models.filter((m) => shiftTargets.has(m.name) && !m.template && !m.loading && !m.failed && !onScreen.has(m.name));
    while (shiftReady + shiftLoading < C.shiftReserve && cands.length && loadingCount < C.maxLoads) {
      loadModel(cands.splice(randInt(cands.length), 1)[0]);
      shiftLoading++;
    }
  }
  const reserved = Math.min(shiftReady + shiftLoading, C.shiftReserve);
  let want = C.poolSize + reserved - ready - loadingCount;
  if (want > 0 && loadingCount < C.maxLoads) {
    const cands = models.filter((m) => !m.template && !m.loading && !m.failed && !onScreen.has(m.name));
    const fav = cands.find((m) => m.name === C.favorite.name);
    if (fav) { loadModel(fav); want--; cands.splice(cands.indexOf(fav), 1); }
    while (want > 0 && cands.length && loadingCount < C.maxLoads) {
      const m = cands.splice(randInt(cands.length), 1)[0];
      loadModel(m);
      want--;
    }
  }
  // Too many loaded but unused: free the ones used longest ago (never the shape-shift reserve).
  const idle = idleModels;                // (one list, used again: this runs twice a second)
  let nIdle = 0;
  let keepShift = C.shiftReserve;
  for (const m of models) {
    if (!m.template || onScreen.has(m.name)) continue;
    if (shiftTargets.has(m.name) && keepShift > 0) { keepShift--; continue; }
    idle[nIdle++] = m;
  }
  idle.length = nIdle;
  if (idle.length > C.poolSize + C.poolSpare) {
    idle.sort((p, q) => p.lastUsed - q.lastUsed);
    for (let i = 0; i < idle.length - (C.poolSize + C.poolSpare); i++) if (idle[i].lastUsed > 0) unloadModel(idle[i]);
  }
}

// Every model shown right now (GatherSceneMeshes): items (also popping), standing and popping originals, the
// scene's static meshes and whatever the shape-shift spots show.
const onScreenSet = new Set();
function gatherOnScreen() {
  const s = onScreenSet;
  s.clear();
  for (const it of world.items) s.add(it.model.name);
  for (const o of world.originals) if (!o.gone) s.add(o.name);
  for (const n of staticNames) s.add(n);
  const extra = world.modelsOnScreen();
  if (extra) for (const n of extra) s.add(n);
  return s;
}

// ------------------------------------------------------------------ choosing what falls, how and where
// Motion counters (UE ChooseMotion): every 3rd big pick flutters (FeatherShare 1/3), 2 of 3 small ones.
const picks = { big: 0, bigFeathers: 0, small: 0, smallFeathers: 0 };

function resolveSize(smallShare = C.smallShare) {
  const lo = C.sizeMin, hi = C.sizeMax;
  const share = clamp(smallShare, 0.05, 0.95);
  const p = Math.log(0.5) / Math.log(share);
  const u = Math.pow(Math.random(), p);
  return Math.exp(Math.log(lo) + (Math.log(hi) - Math.log(lo)) * u);
}

function chooseMotion(model, small) {
  const aB = model.allowBounce !== false, aW = model.allowWalk !== false, aF = model.allowFlutter !== false;
  let w0 = aB ? Math.max(0, C.bounceWeight) : 0, w1 = aW ? Math.max(0, C.walkWeight) : 0;
  const w2 = aF ? Math.max(0, C.flutterWeight) : 0;
  if (w0 + w1 + w2 < 1e-6) {
    w0 = aB ? 1 : 0; w1 = aW ? 1 : 0;
    if (!aB && !aW && !aF) return 'bounce';
  }
  const share = small ? C.featherShareSmall : C.featherShare;
  const N = small ? ++picks.small : ++picks.big;
  const feathers = small ? picks.smallFeathers : picks.bigFeathers;
  if (aF && Math.floor(share * N + 1e-3) > feathers) {
    if (small) picks.smallFeathers++; else picks.bigFeathers++;
    return 'flutter';
  }
  if (w0 + w1 > 0) return Math.random() * (w0 + w1) < w0 ? 'bounce' : 'walk';
  return aF ? 'flutter' : 'bounce';
}

// Is this floor point where rain may land? With the live camera, inside the composition's landing box (the margin box
// of the screen's profile, a little wider, inside LAYOUT.landing: e.g. on a landscape phone not behind the cards).
const ndc = new THREE.Vector3();
function inView(x, y) {
  ndc.set(x / 100, (C.groundZ + 20) / 100, y / 100).project(camera);
  const b = composer.landBox;
  return ndc.x > b.l && ndc.x < b.r && ndc.y > b.b && ndc.y < b.t && ndc.z < 1;
}

// How high above this floor point the top edge of the picture is (cm, absolute Z).
function topOfView(x, y) {
  let lo = C.groundZ, hi = C.groundZ + 3000;
  for (let k = 0; k < 24; k++) {
    const mid = (lo + hi) / 2;
    ndc.set(x / 100, mid / 100, y / 100).project(camera);
    if (ndc.y < 1 && ndc.z < 1) lo = mid; else hi = mid;
  }
  return Math.min(lo, C.groundZ + C.dropHeightMax);
}

// A free floor spot near a wanted point (rings of 20 cm outward), or null when nothing within `rings` is free.
// `ignore` (optional): a floor occupant (and its reserved landings) that does not count, e.g. the victim about to
// be replaced there. The rings only take places where rain may land (inView); `needView` checks the wanted point
// itself too (scroll rain; a tap's own point is where the finger is).
// The point returned is one reused object (a search tries up to a few thousand places): copy it, do not keep it.
const _spot = { x: 0, y: 0 };
function freeSpotNear(want, r, ignore = null, rings = 14, needView = false) {
  const wx = want.x, wy = want.y, q = _spot, p = _spot;
  q.x = wx; q.y = wy;
  world.clampToFloor(q, r);
  world.pushOut(q, r);
  if ((!needView || inView(q.x, q.y)) && space.isFreeFor(q.x, q.y, r, null, ignore)) return q;
  for (let ring = 1; ring <= rings; ring++) {
    const d = ring * 20, steps = 8 + ring * 2, a0 = rand(0, 2 * Math.PI);
    for (let k = 0; k < steps; k++) {
      const a = a0 + k / steps * 2 * Math.PI;
      p.x = wx + Math.cos(a) * d; p.y = wy + Math.sin(a) * d;
      world.clampToFloor(p, r);
      world.pushOut(p, r);
      if (!inView(p.x, p.y)) continue;
      if (space.isFreeFor(p.x, p.y, r, null, ignore)) return p;
    }
  }
  return null;
}
// A free spot as an aim (no victim), or null.
function freeAim(want, r, rings = 14, needView = false) {
  const q = want ? freeSpotNear(want, r, null, rings, needView) : null;
  return q ? { x: q.x, y: q.y, victim: null } : null;
}

// ------------------------------------------------------------------ replacement (入れ替え) and keeping the count
const victimGone = (v) => (v.kind === 'orig' ? v.popping || v.gone : v.removing || v.disposed);
const actorDead = (a) => (a.kind === 'orig' ? a.popping || a.gone : a.removing || a.disposed);

function filterInPlace(arr, keep) {
  let j = 0;
  for (let i = 0; i < arr.length; i++) if (keep(arr[i])) arr[j++] = arr[i];
  arr.length = j;
}
function removeFrom(arr, x) { const i = arr.indexOf(x); if (i >= 0) arr.splice(i, 1); }

// PurgeClaims: drop claims whose faller is gone, popping or already down, or whose victim is going; returns the
// set of still-claimed victims (world.awaited).
const purgeOne = (victim, item) => {
  if (item.disposed || item.removing || item.landed || victimGone(victim)) {
    world.claims.delete(item);
    if (victim.kind === 'item' && !victimGone(victim)) victim.hold = false;   // web: nobody comes for it after all
  }
  else world.awaited.add(victim);
};
const purgeSpot = (spot, actor) => { if (actor.kind === 'orig' ? actor.gone : actor.disposed) world.spots.delete(actor); };
function purgeClaims() {
  if (world.awaited.size) world.awaited.clear();   // (clear() allocates even on an empty set; this runs every frame)
  world.claims.forEach(purgeOne);
  world.spots.forEach(purgeSpot);
  // Web: a tap refill that took over a popped faller's claim keeps its victim reserved until it falls.
  for (const rf of tapRefills) if (rf.victim && !victimGone(rf.victim)) world.awaited.add(rf.victim);
  return world.awaited;
}
const keepOriginal = (o) => !o.gone && !o.popping;
const keepLanded = (it) => !it.removing && !it.disposed;
function cleanQueues() {
  filterInPlace(world.originalQueue, keepOriginal);
  filterInPlace(world.landedQueue, keepLanded);
}

// RemoveOccupant: the victim pops (an item via its own pop, an original like a Vanisher).
function removeOccupant(v) {
  if (v.kind === 'item') { removeFrom(world.landedQueue, v); v.remove(); }
  else { removeFrom(world.originalQueue, v); v.beginPop(); }
}

// Claim a victim: the faller aims at where it stands; an item stands still and waits (HoldStill).
function claimSpot(v) {
  let x, y;
  if (v.kind === 'orig') { x = v.home.x + v.wander.x; y = v.home.y + v.wander.y; }
  else { x = v.pos.x; y = v.pos.y; v.holdStill(); }
  const s = world.spots.get(v);
  if (s) { s.x = x; s.y = y; } else world.spots.set(v, { x, y });
  return { x, y, victim: v };
}

function canBeVictim(v, claimed) {
  if (claimed.has(v) || victimGone(v)) return false;
  return v.kind === 'item' || world.spots.has(v);
}

// The poster place farthest from everything standing there now (the refill path of PickAimSpot).
// onScreenOnly: only places where rain may land (null when there is none); else any place when none is.
const occupied = [];            // where things stand, as x, y pairs (one list, written over on every call)
let nOccupied = 0;
const addOccupied = (s, a) => {
  if (actorDead(a)) return;
  const o = occupied;
  if (a.kind === 'orig') { o[nOccupied++] = a.fx; o[nOccupied++] = a.fy; }
  else if (a.landed) { o[nOccupied++] = a.pos.x; o[nOccupied++] = a.pos.y; }
  else { o[nOccupied++] = s.x; o[nOccupied++] = s.y; }
};
function emptiestSpot(onScreenOnly = false) {
  const occ = occupied;
  nOccupied = 0;
  world.spots.forEach(addOccupied);
  occ.length = nOccupied;
  // Web: only places on screen (any place when none is).
  let best = null, bestD = -1;
  for (let pass = 0; pass < (onScreenOnly ? 1 : 2) && !best; pass++) {
    for (const d of world.defaultSpots) {
      if (pass === 0 && !inView(d.x, d.y)) continue;
      let near = Infinity;
      for (let i = 0; i < occ.length; i += 2) near = Math.min(near, (occ[i] - d.x) ** 2 + (occ[i + 1] - d.y) ** 2);
      if (near > bestD) { bestD = near; best = d; }
    }
  }
  return best;
}

// PickAimSpot, with the web's tap rule. Returns {x, y, victim} or null (everything is spoken for: wait).
function pickAim(kind, point, r) {
  const claimed = purgeClaims();
  cleanQueues();
  let adding = 0;
  for (const it of world.items) if (!it.removing && !it.landed && !world.claims.has(it)) adding++;
  adding += refillsAdding();             // web: a tap refill waiting to fall holds its slot
  const tap = kind === 'tap' && point;
  if (world.originalQueue.length + world.landedQueue.length + adding < world.floorTarget) {
    // Below the target (something went missing): add one, nobody pops. (Nowhere free: replace one after all.)
    const add = tap ? freeAim(point, r) : freeAim(emptiestSpot(), r, 14, true);
    if (add) return add;
  }
  let victim = null;
  if (tap) {
    // Web: the unclaimed one nearest the tap is replaced, so it lands near the finger.
    let bestD = Infinity;
    const consider = (v) => {
      if (!canBeVictim(v, claimed)) return;
      const d = hypot2(v.fx - point.x, v.fy - point.y);
      if (d < bestD) { bestD = d; victim = v; }
    };
    world.originalQueue.forEach(consider);
    world.landedQueue.forEach(consider);
  } else {
    // UE order: the poster's originals first (queue order), then the oldest landed. Web: the first one standing on
    // screen in that order, so the newcomer comes down where it can be seen (then any, as UE).
    const ok = (v) => canBeVictim(v, claimed) && inView(v.fx, v.fy);
    const any = (v) => canBeVictim(v, claimed);
    victim = world.originalQueue.find(ok) || world.landedQueue.find(ok)
      || world.originalQueue.find(any) || world.landedQueue.find(any) || null;
  }
  if (victim && !tap && !inView(victim.fx, victim.fy)) {
    // Web: scroll rain always lands where it can be seen. The victim is off screen (no one on screen is free to
    // be replaced): it is still the one replaced (the floor count is kept), but the newcomer comes down at the
    // emptiest free place on screen. No such place: wait.
    const spot = emptiestSpot(true);
    const q = spot ? freeSpotNear(spot, r, null, 14, true) : null;
    if (!q) return null;
    const aim = claimSpot(victim);
    aim.x = q.x; aim.y = q.y;
    return aim;
  }
  if (victim) {
    const aim = claimSpot(victim);
    // Web: the newcomer may be bigger than its victim. If its own footprint at the victim's place would touch a
    // neighbour (a shape-shift spot, another faller's spot, ...), it comes down at the nearest free place instead
    // (the victim and its place do not count). Nothing free nearby: the victim's place, as UE.
    const q = freeSpotNear(aim, r, victim, 6, !tap);
    if (q) { aim.x = q.x; aim.y = q.y; }
    return aim;
  }
  // Web: nothing free to replace: land by the finger, or the free place nearest to it anywhere on the floor.
  if (tap) return freeAim(point, r, 45);
  return null;
}

// FreeOneModel: every model is on screen. Wait while something pops; else pop one early (no replacement).
function freeOneModel() {
  if (world.originals.some((o) => o.popping) || world.items.some((i) => i.removing)) return true;
  const claimed = purgeClaims();
  for (const o of world.originalQueue) if (!claimed.has(o) && modelByName.has(o.name)) { removeOccupant(o); return true; }
  for (const it of world.landedQueue) if (!claimed.has(it) && modelByName.has(it.model.name)) { removeOccupant(it); return true; }
  return false;
}

function addItem(item) {
  world.items.push(item);
  item.model.lastUsed = world.clock + 1;
  for (const fn of world.itemHooks) fn(item);
}

// One new thing falls. kind 'tap' (point = floor point under the finger) or 'scroll'.
// sizeOverride (web): the size a tap or long press asked for; null = the usual random size (scroll rain).
// refill (web): a tap refill (tapThing), which comes down where the popped thing stood (refillAim).
// Returns 'ok', 'later' (no model loaded yet), 'wait' (everything is spoken for) or 'full'.
function spawn(kind = 'scroll', point = null, sizeOverride = null, refill = null) {
  if (!started) return 'later';
  if (world.items.length >= C.maxActiveItems) return 'full';
  // This device's limit of things in the air at once (js/layout-config.js tiers.*.maxFalling).
  let flying = 0;
  for (const it of world.items) if (!it.landed && !it.removing) flying++;
  if (flying >= T.maxFalling) return 'full';
  const onScreen = gatherOnScreen();
  let eligible = C.uniqueModels ? models.filter((m) => !m.failed && !onScreen.has(m.name)) : models.filter((m) => !m.failed);
  if (!eligible.length) {
    if (freeOneModel()) return 'wait';
    eligible = models.filter((m) => !m.failed);          // nothing could be freed: a repeat is better than no rain
  }
  const ready = eligible.filter((m) => m.template);
  if (!ready.length) { ensurePool(); return 'later'; }
  const fav = ready.find((m) => m.name === C.favorite.name);
  const rest = ready.filter((m) => m !== fav);
  const favorite = !!fav && (!rest.length || Math.random() < C.favorite.chance);
  const model = favorite ? fav : rest[randInt(rest.length)];
  const size = sizeOverride != null ? sizeOverride
    : favorite ? resolveSize(1 - C.favorite.largeShare) : resolveSize();
  const saved = { ...picks };
  const motion = chooseMotion(model, world.isSmall(size));
  const s = size * (model.scale > 0 ? model.scale : 1);
  // Its whole footprint (= Item.sepR) plus a margin: nothing may stand there when it lands.
  const halfFoot = Math.max(1, model.extent[0] * s, model.extent[1] * s);
  const aim = refill ? refillAim(refill, halfFoot + 10)
    : C.aimAtVanishingSpots && C.keepFloorCount && world.floorTarget > 0 && world.defaultSpots.length
    ? pickAim(kind, point, halfFoot + 10)
    : freeAim(point || world.defaultSpots[randInt(world.defaultSpots.length)] || C.walkArea, halfFoot + 10);
  if (!aim) { Object.assign(picks, saved); return 'wait'; }   // nowhere free right now: try again later
  // Straight down from just above the top edge of the picture.
  const top = topOfView(aim.x, aim.y);
  const item = new Item(world, model, motion, size, {
    x: aim.x, y: aim.y, z: top + 2 * model.extent[2] * s + 10, viewTop: top,
    featherSeconds: rand(C.featherSeconds[0], C.featherSeconds[1]),
  });
  world.spots.set(item, { x: item.land.x, y: item.land.y });
  if (aim.victim) world.claims.set(item, aim.victim);
  addItem(item);
  // Its landing spot is reserved right away, so another drop in this same frame (or the next input event) does
  // not pick the same place.
  space.rebuild();
  ensurePool();
  return 'ok';
}

// HandleLanding (cpp:3788-3813): the faller's victim pops now (if it has not already), nearby originals tremble.
function handleLanding(item) {
  if (!item.removing) {
    if (!world.landedQueue.includes(item)) world.landedQueue.push(item);
    const v = world.claims.get(item);
    if (v !== undefined) {
      world.claims.delete(item);
      if (!victimGone(v)) removeOccupant(v);
    }
  }
  shakeNear(world, item.pos.x, item.pos.y, 1);
  enforceGroundLimit(Infinity);
}

// EnforceGroundLimit (keep-count mode): above the target the oldest unclaimed goes, originals first.
function enforceGroundLimit(maxPops) {
  cleanQueues();
  const target = Math.max(world.floorTarget, 1);
  const oq = world.originalQueue, lq = world.landedQueue;
  if (oq.length + lq.length <= target || maxPops <= 0) return;
  const claimed = purgeClaims();
  let pops = 0;
  for (let guard = 0; guard < 1000 && oq.length + lq.length > target && pops < maxPops; guard++) {
    const pick = oq.find((v) => !claimed.has(v)) || lq.find((v) => !claimed.has(v)) || oq[0] || lq[0];
    if (!pick) break;
    removeOccupant(pick);
    pops++;
  }
}

// Web: the victim starts its pop just early enough that the burst comes as the newcomer touches down.
const earlyPop = (victim, item) => {
  if (item.removing || item.landed || item.disposed || victimGone(victim)) return;
  if (item.timeToLand() <= 0.55 * C.popDuration) { world.claims.delete(item); removeOccupant(victim); }
};

// ------------------------------------------------------------------ web: a tap on a thing makes it pop
// (the user's choice, 2026-12-12) Tapping anything on screen except the globe (fallen things, things still falling,
// the poster's floor objects, the shape-shifters, the grass) makes it vanish at once in a burst of crumbs (no
// swelling first, unlike a replaced thing); right away one new thing falls where it stood. A tap on empty sky or floor (or on the globe) still drops a small one.
//   Count: a popped floor thing leaves a gap the refill fills; a shape-shifter or grass clump is gone for good and
//   its refill is one more on the floor (floorTarget + 1). A popped faller that was on its way to replace someone
//   hands that claim to its refill. A refill waiting to fall holds its slot (pickAim counts it), and it keeps
//   trying until it can fall (things in the air at the limit, no model loaded yet, ...).
const tapRay = new THREE.Raycaster();
const _tapNdc = new THREE.Vector2();
const tapPops = [];             // shape-shifters and grass popping: { obj, base, age, burst, x, y, z, size, mat, onEnd, owner }
const tapRefills = [];          // { at, until (world.clock), point, victim, ignore }: falls once the popped one is gone
const poppingShifters = [];     // shape-shifters popping after a tap: their model still counts as shown
const _tapBox = new THREE.Box3(), _tapV = new THREE.Vector3(), _tapS = new THREE.Vector3();
const REFILL_TRY_SECONDS = 20;  // a refill that still cannot fall after this long is given up
const TAP_GROW_MAX = 6;         // shape-shifters/grass popped by taps add at most this many to the floor count

function firstMaterial(obj) {
  let mat = null;
  obj.traverse((m) => { if (!mat && m.isMesh) mat = Array.isArray(m.material) ? m.material[0] : m.material; });
  return mat;
}

// What is under the finger: { kind, thing } or null. The nearest visible hit wins. The globe and things already
// popping block the ray too (kind 'globe' / 'busy'), so nothing behind them pops.
function thingAt(clientX, clientY) {
  const r = canvas.getBoundingClientRect();
  _tapNdc.set(((clientX - r.left) / r.width) * 2 - 1, -((clientY - r.top) / r.height) * 2 + 1);
  tapRay.setFromCamera(_tapNdc, camera);
  const owners = new Map(), roots = [];
  const add = (obj, kind, thing) => { if (obj && obj.parent && !owners.has(obj)) { owners.set(obj, { kind, thing }); roots.push(obj); } };
  for (const it of world.items) if (!it.disposed) add(it.root, it.removing ? 'busy' : 'item', it);
  for (const o of world.originals) if (!o.gone && o.node.visible) add(o.node, o.popping ? 'busy' : 'orig', o);
  for (const sp of world.shapeShiftSpots) if (sp.shifter) add(sp.shifter.root, 'shift', sp);
  for (const p of tapPops) add(p.owner, 'busy', null);
  for (const g of grassThings) if (!g.popping && g.node.visible) add(g.node, 'grass', g);
  if (world.globe.pivot) add(world.globe.pivot, 'globe', null);
  const hits = tapRay.intersectObjects(roots, true);
  for (const h of hits) {
    let o = h.object, visible = true;
    for (let q = o; q; q = q.parent) if (!q.visible) { visible = false; break; }
    if (!visible) continue;
    while (o && !owners.has(o)) o = o.parent;
    if (o) return owners.get(o);
  }
  return null;
}

// A new shape-shifter falls onto its spot (item time, the rain's gravity), lands with a "ぷるん" and then changes as
// usual (its timer waits until it has landed).
const shifterDrops = [];        // { sh, baseY (m), h (cm above its spot), vz (cm/s) }
const SHIFT_DROP_CM = 500, SHIFT_DROP_V = -300;
function dropShifter(sh) {
  sh.falling = true;
  const d = { sh, baseY: sh.root.position.y, h: SHIFT_DROP_CM, vz: SHIFT_DROP_V };
  sh.root.position.y = d.baseY + d.h / 100;
  shifterDrops.push(d);
}
function tickShifterDrops(itemDt) {
  for (let i = shifterDrops.length - 1; i >= 0; i--) {
    const d = shifterDrops[i], sh = d.sh;
    if (!world.shifters.includes(sh)) { shifterDrops.splice(i, 1); continue; }   // popped again while falling
    d.vz -= C.gravity * itemDt;
    d.h += d.vz * itemDt;
    sh.timer = Math.max(sh.timer, SHIFT.interval);    // no change while in the air
    if (d.h <= 0) {
      d.h = 0;
      sh.falling = false;
      if (sh.soft) sh.soft.wobble(1);
      shifterDrops.splice(i, 1);
    }
    sh.root.position.y = d.baseY + d.h / 100;
  }
}

// A shape-shifter or a grass clump pops: it bursts into crumbs and is gone.
function popObject(obj, owner, x, y, z, size, mat, onEnd) {
  // Web (user, 2026-12-12): a tapped thing is gone at once, no swelling first (age starts at the end: next frame
  // it bursts into crumbs and is removed).
  tapPops.push({ obj, owner, base: obj.scale.clone(), age: C.popDuration, burst: false, x, y, z, size, mat, onEnd });
}

// Where a refill comes down: its victim's place (a claim handed over from a popped faller), else the nearest free
// place to where the popped thing stood. null: nowhere right now (try again).
function refillAim(rf, r) {
  if (rf.replace) return pickAim('tap', rf.point, r);   // the floor is full for this device: replace the nearest
  const v = rf.victim;
  if (v && !victimGone(v)) {
    let taken = false;
    world.claims.forEach((w) => { if (w === v) taken = true; });
    if (!taken) {
      // As pickAim: it lands where it can be seen, and where its own footprint fits (the victim does not count).
      const aim = claimSpot(v);
      const q = inView(aim.x, aim.y) ? freeSpotNear(aim, r, v, 6, true) : freeSpotNear(rf.point, r, null, 45);
      if (q) { aim.x = q.x; aim.y = q.y; }
      return aim;
    }
  }
  rf.victim = null;
  const q = freeSpotNear(rf.point, r, rf.ignore, 45);
  return q ? { x: q.x, y: q.y, victim: null } : null;
}
// Refills not yet in the air that add one to the floor (they hold their slot in pickAim).
function refillsAdding() {
  let n = 0;
  for (const rf of tapRefills) if (!rf.replace && (!rf.victim || victimGone(rf.victim))) n++;
  return n;
}

function tickTapPops(itemDt) {
  for (let i = tapPops.length - 1; i >= 0; i--) {
    const p = tapPops[i];
    p.age += Math.min(itemDt, 0.25);
    const t = clamp(p.age / C.popDuration, 0, 1);
    p.obj.scale.copy(p.base).multiplyScalar(Math.max(0.001, vanishScale(t)));
    if (t >= 0.55 && !p.burst) { p.burst = true; world.spawnCrumbs(p.x, p.y, p.z, p.size, p.mat); }
    if (t >= 1) { tapPops.splice(i, 1); p.onEnd(); }
  }
  for (let i = 0; i < tapRefills.length; i++) {
    const rf = tapRefills[i];
    if (world.clock < rf.at) continue;
    const res = world.clock > rf.until ? 'give up' : spawn('tap', rf.point, null, rf);
    if (res === 'ok' || res === 'give up') { tapRefills.splice(i, 1); i--; }
    else rf.at = world.clock + 0.25;    // cannot fall yet (sky full, no model loaded, no room): try again soon
    if (res === 'ok') break;            // at most one new faller a frame
  }
}

// Pops what was tapped; true when the tap is used up (something popped, or it hit something already popping).
const coverEls = [...document.querySelectorAll('.card, .topbar')];
function tapThing(clientX, clientY) {
  // Over a card or the top bar the scene is hidden: nothing behind it pops (the tap drops one, as before).
  for (const el of coverEls) {
    const r = el.getBoundingClientRect();
    if (clientX >= r.left && clientX <= r.right && clientY >= r.top && clientY <= r.bottom) return false;
  }
  const hit = thingAt(clientX, clientY);
  if (!hit || hit.kind === 'globe') return false;
  if (hit.kind === 'busy') return true;
  const { kind, thing } = hit;
  // Something is already falling to take its place (it was chosen as someone's victim): that one is the newcomer.
  let awaited = false;
  world.claims.forEach((v) => { if (v === thing) awaited = true; });
  // A refill already coming to replace it: that refill now just fills its place.
  for (const q of tapRefills) if (q.victim === thing) { q.victim = null; awaited = true; }
  const rf = { at: 0, until: 0, point: null, victim: null, ignore: null, replace: false };
  // A shape-shifter or grass clump gone for good makes room for one more on the floor, up to a few more than this
  // device keeps (phones stay light); past that its refill replaces the nearest one instead.
  const grow = () => {
    if (world.floorTarget < world.floorTargetTier + TAP_GROW_MAX) world.floorTarget += 1;
    else rf.replace = true;
  };
  if (kind === 'item') {
    const s = world.spots.get(thing);
    rf.point = thing.landed || !s ? { x: thing.pos.x, y: thing.pos.y } : { x: s.x, y: s.y };
    const v = world.claims.get(thing);
    if (v !== undefined) {
      // A faller on its way to replace someone: its refill takes over that claim (the victim stays reserved meanwhile).
      world.claims.delete(thing);
      if (v.kind === 'item') v.hold = false;
      if (!victimGone(v)) rf.victim = v;
    }
    rf.ignore = thing;
    removeOccupant(thing);
    thing.removeAge = C.popDuration;        // web (user, 2026-12-12): gone at once, no swelling first
  } else if (kind === 'orig') {
    rf.point = { x: thing.fx, y: thing.fy };
    rf.ignore = thing;
    removeOccupant(thing);
    thing.popAge = C.popDuration;           // gone at once (bursts on the next frame)
  } else if (kind === 'shift') {
    // Web (user, 2026-12-12): a popped shape-shifter comes back: a new one falls onto the same spot and goes on
    // changing. Its spot stays reserved (nothing else lands there) and no ordinary refill is dropped.
    const spot = thing, sh = spot.shifter;
    removeFrom(world.shifters, sh);
    poppingShifters.push(sh);                  // its model counts as shown until it is gone
    _tapBox.setFromObject(sh.root).getCenter(_tapV);
    popObject(sh.popG, sh.root, spot.fx, spot.fy, _tapV.y * 100, sh.targetLongest / 2, firstMaterial(sh.root),
      () => { scene.remove(sh.root); removeFrom(poppingShifters, sh); });
    const nsh = makeShifter(spot, SHIFT.interval);
    // It comes back as a random model (user, 2026-12-12), one not on screen; none loaded: its original model.
    const pick = nsh.chooseNext();
    if (pick) { nsh.applyMesh(pick); nsh.applyPose(1); nsh.setupWobble(); spot.sepR = Math.max(spot.r, nsh.circle.r); }
    dropShifter(nsh);
    return true;
  } else {
    const g = thing;
    g.popping = true;
    _tapBox.setFromObject(g.node);
    _tapBox.getCenter(_tapV);
    _tapBox.getSize(_tapS);
    rf.point = { x: _tapV.x * 100, y: _tapV.z * 100 };
    grow();
    popObject(g.node, g.node, rf.point.x, rf.point.y, _tapV.y * 100, Math.max(10, Math.max(_tapS.x, _tapS.z) * 50),
      firstMaterial(g.node), () => { g.node.visible = false; removeFrom(staticNames, g.mesh); });
  }
  world.clampToFloor(rf.point, 20);
  if (!awaited) {
    rf.at = world.clock;                     // the new one starts falling right away
    rf.until = rf.at + REFILL_TRY_SECONDS;
    tapRefills.push(rf);
  }
  return true;
}

// ------------------------------------------------------------------ the start: the poster's floaters drop at once
// Where each floater will come down: straight below, or the nearest free place if something stands there
// (web: UE lets them land on top of the poster's objects).
function resolveLandings() {
  const placed = [];
  const isFree = (x, y, r) => {
    for (const o of world.originals) if ((o.fx - x) ** 2 + (o.fy - y) ** 2 < (o.sepR + r) ** 2) return false;
    for (const s of world.shapeShiftSpots) if ((s.fx - x) ** 2 + (s.fy - y) ** 2 < (s.sepR + r) ** 2) return false;
    for (const q of placed) if ((q.x - x) ** 2 + (q.y - y) ** 2 < (q.r + r) ** 2) return false;
    return true;
  };
  for (const f of floaters) {
    const a = f.entry, m = modelByName.get(a.mesh);
    const ext = m ? m.extent : a.mesh_extent;
    f.halfFoot = Math.max(ext[0], ext[1]) * a.drop_scale;
    const r = f.halfFoot;                 // its whole footprint (= Item.sepR)
    const want = { x: a.foot[0], y: a.foot[1] };
    world.clampToFloor(want, f.halfFoot);
    world.pushOut(want, f.halfFoot);
    let best = isFree(want.x, want.y, r) ? want : null;
    for (let ring = 1; ring <= 20 && !best; ring++) {
      const d = ring * 12, steps = 10 + ring * 2, a0 = rand(0, 2 * Math.PI);
      for (let k = 0; k < steps; k++) {
        const ang = a0 + k / steps * 2 * Math.PI;
        const p = { x: want.x + Math.cos(ang) * d, y: want.y + Math.sin(ang) * d };
        world.clampToFloor(p, f.halfFoot);
        world.pushOut(p, f.halfFoot);
        if (isFree(p.x, p.y, r)) { best = p; break; }
      }
    }
    f.land = best || want;
    placed.push({ x: f.land.x, y: f.land.y, r });
  }
}

function startDrop() {
  if (started) return;
  started = true;
  resolveLandings();
  let dropped = 0;
  for (const f of floaters) {
    const a = f.entry;
    const model = modelByName.get(a.mesh) || {
      name: a.mesh, scale: 0, extent: a.mesh_extent, origin: a.mesh_origin, template: null, lastUsed: 0,
    };
    const motion = chooseMotion(model, false);   // floaters always count as big (FeatherShare 1/3)
    const item = new Item(world, model, motion, a.drop_scale, {
      x: a.foot[0], y: a.foot[1], z: a.foot[2], yaw: a.rot[1] * D2R,
      featherSeconds: rand(C.featherSeconds[0], C.featherSeconds[1]),
      landX: f.land.x, landY: f.land.y, node: f.node, original: true,
    });
    world.spots.set(item, { x: item.land.x, y: item.land.y });
    world.defaultSpots.push({ x: item.land.x, y: item.land.y });
    addItem(item);
    dropped++;
  }
  floaters = [];
  // FloorTarget = OriginalQueue + dropped (37 in this level). Phones and lower tiers (web) left some out in load(),
  // so for them this is already world.floorTargetTier (25 on touch devices).
  world.floorTarget = !C.keepFloorCount ? 0 : world.originalQueue.length + dropped;
}

// ------------------------------------------------------------------ input: tap = one, scroll = a stream
const raycaster = new THREE.Raycaster();
const floorPlane = new THREE.Plane(new THREE.Vector3(0, 1, 0), -C.groundZ / 100);
const pending = [];          // drops waiting for a model to finish loading: { kind, point, size, t }
let lastTap = 0;
let down = null;

function request(kind, point, size = null) {
  const r = spawn(kind, point, size);
  if (r === 'later' && started) {
    if (pending.length >= C.maxPending) pending.shift();
    pending.push({ kind, point, size, t: performance.now() });
  }
}

// Web: a tap drops a small one (the smaller half of SizeMin..SizeMax, spread like UE's sizes).
function smallSize() {
  const lo = C.sizeMin, mid = Math.sqrt(C.sizeMin * C.sizeMax);
  return Math.exp(Math.log(lo) + (Math.log(mid) - Math.log(lo)) * Math.random() * 0.98);
}

// Web: a long press drops a big one, bigger the longer it was held (js/config.js hold).
function holdSize(heldMs) {
  const H = C.hold;
  const u = clamp((heldMs - H.holdMs) / Math.max(1, H.fullMs - H.holdMs), 0, 1);
  return H.sizeFrom + (H.sizeTo - H.sizeFrom) * u;
}

// Web: a tap also makes one of the shape-shifters (ランダムな1つ) change now. The 5-second changes go on as well.
function shiftOneNow() {
  if (!C.tapShiftsOne) return;
  const idle = world.shifters.filter((sh) => sh.step === 0 && !sh.falling);
  if (idle.length) idle[randInt(idle.length)].shiftNow();
}

// (r: the canvas's box on screen, when the caller has it already: a tap in the sky asks for up to 25 points.)
const _floorHit = new THREE.Vector3();
function floorPointAt(clientX, clientY, r = canvas.getBoundingClientRect()) {
  const v = _tapNdc.set(((clientX - r.left) / r.width) * 2 - 1, -((clientY - r.top) / r.height) * 2 + 1);
  raycaster.setFromCamera(v, camera);
  const hit = _floorHit;
  if (!raycaster.ray.intersectPlane(floorPlane, hit)) return null;
  return { x: hit.x * 100, y: hit.z * 100 };
}

window.addEventListener('pointerdown', (e) => {
  if (e.target.closest('a, button, input, select, textarea, label, [data-no-drop]')) return;
  down = { x: e.clientX, y: e.clientY, t: performance.now(), id: e.pointerId };
}, { passive: true });
window.addEventListener('pointermove', (e) => {
  if (down && down.id === e.pointerId && hypot2(e.clientX - down.x, e.clientY - down.y) > 12) down.moved = true;
}, { passive: true });
window.addEventListener('pointerup', (e) => {
  if (!down || down.id !== e.pointerId) return;
  const moved = down.moved || hypot2(e.clientX - down.x, e.clientY - down.y) > 12;
  const held = performance.now() - down.t;
  down = null;
  if (moved) return;                   // that was a swipe (scrolling), not a tap
  const now = performance.now();
  if (now - lastTap < C.tapCooldownMs) return;
  lastTap = now;
  if (held < C.hold.holdMs && started && tapThing(e.clientX, e.clientY)) return;   // タップした物が はじける
  const p = tapFloorPoint(e.clientX, e.clientY);
  if (held >= C.hold.holdMs) {
    request(p ? 'tap' : 'scroll', p, holdSize(held));   // 長押し: a big one, sized by how long it was held
  } else {
    request(p ? 'tap' : 'scroll', p, smallSize());      // タップ: a small one, and one shape-shifter changes
    shiftOneNow();
  }
}, { passive: true });
// A long press on a phone would open the browser's menu (or start selecting text): not while it means a drop.
window.addEventListener('contextmenu', (e) => {
  if (down && !e.target.closest('a, button, input, select, textarea, label, [data-no-drop]')) e.preventDefault();
});

// The floor point a tap means: where the finger is, or, for a tap in the sky or beyond the far edge, the first
// floor point straight below it on screen (same column), so the thing falls down under the finger. null when that
// column never crosses the floor.
function tapFloorPoint(clientX, clientY) {
  const p = floorPointAt(clientX, clientY);
  if (p && world.insideFloor(p.x, p.y, 20)) return p;
  const r = canvas.getBoundingClientRect(), bottom = r.top + r.height;
  const N = 24;
  for (let k = 1; k <= N; k++) {
    const q = floorPointAt(clientX, clientY + (bottom - clientY) * k / N, r);
    if (q && world.insideFloor(q.x, q.y, 20)) return q;
  }
  if (p) world.clampToFloor(p, 20);   // beside the floor (left or right of it): its nearest edge
  return p;
}
window.addEventListener('pointercancel', () => { down = null; }, { passive: true });

// Scrolling (page scroll, the wheel at the page ends, swipes at the page ends) makes it rain and spins the globe.
let scrollAcc = 0, lastScrollY = window.scrollY, lastScrollDrop = 0;
let globePx = 0;                // signed scroll pixels since the last frame (down = +), for the globe
// performance.now() of the last screen-size / text-layout change. The page reflows then (the text sizes follow the
// screen), and the browser moves scrollY by itself (scroll anchoring, clamping): that is not the user scrolling.
let layoutChangedAt = -Infinity;
const LAYOUT_SCROLL_IGNORE_MS = 500;
const maxScrollY = () => Math.max(0, document.documentElement.scrollHeight - window.innerHeight);
function addScroll(delta) {
  globePx += delta;
  scrollAcc += Math.abs(delta);
  const now = performance.now();
  if (scrollAcc >= C.scrollDistancePx && now - lastScrollDrop >= C.scrollMinIntervalMs) {
    scrollAcc = Math.min(scrollAcc - C.scrollDistancePx, C.scrollDistancePx * 2);   // fast flicks don't pile up a backlog
    lastScrollDrop = now;
    request('scroll', null);
  }
}
window.addEventListener('scroll', () => {
  // Clamped to the page, so the rubber-band bounce at the ends (iOS) is not counted twice (touches count there).
  const y = clamp(window.scrollY, 0, maxScrollY());
  // Just after a resize or a rotation the jump comes from the reflow: follow it without rain or globe spin.
  if (performance.now() - layoutChangedAt >= LAYOUT_SCROLL_IGNORE_MS) addScroll(y - lastScrollY);
  lastScrollY = y;
}, { passive: true });
// At the top or bottom of the page the page can't move, but turning the wheel still makes it rain.
window.addEventListener('wheel', (e) => {
  const atTop = window.scrollY <= 0 && e.deltaY < 0;
  const atEnd = window.scrollY >= maxScrollY() - 1 && e.deltaY > 0;
  if (!atTop && !atEnd) return;
  const unit = e.deltaMode === 1 ? 16 : e.deltaMode === 2 ? window.innerHeight : 1;   // lines / pages -> px
  addScroll(e.deltaY * unit);
}, { passive: true });
// The same for a finger swiping at the page ends (the page does not move, so no 'scroll' comes).
let touchY = null;
window.addEventListener('touchstart', (e) => { touchY = e.touches.length === 1 ? e.touches[0].clientY : null; }, { passive: true });
window.addEventListener('touchmove', (e) => {
  if (touchY === null || e.touches.length !== 1) return;
  const y = e.touches[0].clientY, d = touchY - y;   // finger up = scrolling down = +
  touchY = y;
  const atTop = window.scrollY <= 0 && d < 0;
  const atEnd = window.scrollY >= maxScrollY() - 1 && d > 0;
  if (atTop || atEnd) addScroll(d);
}, { passive: true });
window.addEventListener('touchend', () => { touchY = null; }, { passive: true });
window.addEventListener('touchcancel', () => { touchY = null; }, { passive: true });

// Globe spin (web, 「くるーっと」): base UE 8 deg/s plus a boost that follows the scroll velocity (direction too).
// Like a flywheel: it spins up quickly while scrolling, then eases back to the base (about 1.5-2 s).
function tickGlobe(dt, realDt) {
  const g = world.globe;
  const v = globePx / Math.max(realDt, 1 / 240);           // px per second (signed)
  globePx = 0;
  const lim = C.globeMaxSpeed;
  const target = clamp(v * C.globeScrollGain, -lim, lim);
  if (target * g.boost < 0 || Math.abs(target) > Math.abs(g.boost)) {
    g.boost += (target - g.boost) * (1 - Math.exp(-dt * C.globeSpinUpRate));   // spin up (or turn) quickly
  } else {
    g.boost *= Math.exp(-dt / C.globeEaseSeconds);                                // ease back to the base
  }
  if (Math.abs(g.boost) < 0.01) g.boost = 0;
  g.speed = clamp(g.baseSpeed + g.boost, -lim, lim);
  if (g.pivot) g.pivot.rotation.y -= g.speed * D2R * dt;
}
document.getElementById('to-top')?.addEventListener('click', (e) => {
  e.preventDefault();
  const calm = window.matchMedia?.('(prefers-reduced-motion: reduce)').matches;
  window.scrollTo({ top: 0, behavior: calm ? 'auto' : 'smooth' });
});

// ------------------------------------------------------------------ fitting the picture to the screen
// The canvas's own CSS size (#scene is 100lvh tall) is watched with a ResizeObserver, so the picture is drawn at the
// shape it is shown at; a phone's URL bar showing or hiding does not change it (nothing happens then).
// On a change: the drawing buffer and camera.aspect follow at once (never stretched); the composition (camera
// distance, aim, FOV: js/layout.js) is solved once the size has settled (LAYOUT.settleMs) and eased in
// (LAYOUT.easeSeconds). Nothing in the scene is reset: falling things keep falling, walkers keep walking.
const htmlEl = document.documentElement;
const contentEl = document.getElementById('content');
// An invisible 100svh probe: the smallest viewport, i.e. what stays visible while a phone's browser bars show. The
// canvas is 100lvh, so (canvas height - probe height) is the strip at its bottom hidden under the bars at page load.
// Both are static (svh / lvh do not change when the bars move), so the composition does not jump with the bars.
const svhProbe = document.createElement('div');
svhProbe.setAttribute('aria-hidden', 'true');
svhProbe.style.cssText = 'position:fixed;left:0;top:0;width:0;height:100vh;height:100svh;'
  + 'visibility:hidden;pointer-events:none;';
document.body.appendChild(svhProbe);
let lastW = 0, lastH = 0;
function resize(force = false) {
  const w = canvas.clientWidth || window.innerWidth, h = canvas.clientHeight || window.innerHeight;
  if (w < 1 || h < 1) return;
  const pr = pixelRatioNow();
  const prChanged = Math.abs(pr - renderer.getPixelRatio()) > 1e-3;   // browser zoom, another monitor, the governor
  if (!force && !prChanged && w === lastW && h === lastH) return;
  if (w !== lastW || h !== lastH) layoutChangedAt = performance.now();   // the page reflows: not user scrolling
  lastW = w; lastH = h;
  if (prChanged) renderer.setPixelRatio(pr);
  renderer.setSize(w, h, false);
  post.setSize(w, h, renderer.getPixelRatio());
  // The text layout (style.css html[data-text]) follows the same profile as the 3D composition, at once.
  const text = profileFor(w / h, h, composer.posterAspect).text || 'top';
  if (htmlEl.dataset.text !== text) { htmlEl.dataset.text = text; layoutChangedAt = performance.now(); }
  // The text column's right edge as style.css draws it now (share of the width), for 'left' / 'side': the scene and
  // the rain's landing area stay to its right (one source for both; no numbers to keep in step by hand).
  let textEdge = 0;
  if (contentEl && (text === 'left' || text === 'side')) {
    const rc = contentEl.getBoundingClientRect();
    const padR = parseFloat(getComputedStyle(contentEl).paddingRight) || 0;
    textEdge = Math.max(0, (rc.right - padR) / w);
  }
  // 'top': how far down the title block reaches (share of the height, as at the top of the page), for profiles
  // that put the scene below it (layout-config.js belowText).
  let textBottom = 0;
  const heroLast = document.querySelector('.hero > :last-child');   // the hint (the hero box itself is 92vh tall)
  if (heroLast && text === 'top') textBottom = Math.max(0, (heroLast.getBoundingClientRect().bottom + window.scrollY) / h);
  // The share of the canvas under a phone's browser bars (0 on computers: svh = lvh there).
  const probeH = svhProbe.clientHeight;
  const bottomInset = LAYOUT.avoidBrowserBar && probeH > 0 ? Math.max(0, 1 - probeH / h) : 0;
  composer.resized(w, h, { bottomInset, textEdge, textBottom, textLayout: text });
  for (const fn of world.resizeHooks) fn(w, h);
}
// Web (user, 2026-12-13): the first card starts right under the picture, whatever the screen size. The hero's height
// (style.css: min(its usual 92svh / 100svh, var(--hero-fit))) is set so the card's top sits at the picture's lowest
// point (Composer.sceneBottom(), the composition being eased to) plus the gap (layout-config.js cardGap). It never
// moves the card further down than before, and the title block's own height is always kept (min-height).
const heroEl = document.querySelector('.hero');
const firstCard = document.querySelector('#content > .card');
function fitHeroToPicture() {
  if (!heroEl || !firstCard) return;
  const pic = composer.sceneBottom();
  if (pic == null) return;
  const h = lastH || window.innerHeight, w = lastW || window.innerWidth;
  const G = LAYOUT.cardGap || { vh: 0.08, vw: 0.045 };
  const gap = Math.min(h * G.vh, w * G.vw);
  const heroTop = heroEl.getBoundingClientRect().top + window.scrollY;
  const cardMargin = parseFloat(getComputedStyle(firstCard).marginTop) || 0;
  const fit = Math.max(0, Math.round(pic * h + gap - heroTop - cardMargin));
  const val = `${fit}px`;
  if (htmlEl.style.getPropertyValue('--hero-fit') === val) return;
  // The page below moves (style.css eases min-height over HERO_EASE_MS): the browser's scroll anchoring may shift
  // scrollY meanwhile, which is not the user scrolling (no rain, no globe spin).
  layoutChangedAt = performance.now() + HERO_EASE_MS;
  htmlEl.style.setProperty('--hero-fit', val);
}
const HERO_EASE_MS = 500;       // style.css .hero transition (0.5s)
composer.onLayout = fitHeroToPicture;
world.resize = () => resize(true);
if (typeof ResizeObserver === 'function') new ResizeObserver(() => resize()).observe(canvas);
window.addEventListener('resize', () => resize());                                     // (older browsers; cheap)
window.addEventListener('orientationchange', () => {
  layoutChangedAt = performance.now();             // the rotation's reflow is not scrolling
  setTimeout(() => { layoutChangedAt = performance.now(); resize(); }, 300);   // some phones report late
});

// ------------------------------------------------------------------ the FPS governor (js/layout-config.js fpsGovernor)
// Too slow for a few seconds: one step lighter each time: the pixel ratio, then the shadows, then the back blur.
// Each step leaves its own undo (undoLast): a step that brings no speed (a frame-rate cap) is put back.
let undoLast = null;
function setShadowMapSize(n) {
  if (sun.shadow.map) { sun.shadow.map.dispose(); sun.shadow.map = null; }
  sun.shadow.mapSize.set(n, n);
}
const governor = new FpsGovernor(() => {
  const G = LAYOUT.fpsGovernor;
  const before = renderer.getPixelRatio();
  prScale *= G.pixelRatioStep;
  if (pixelRatioNow() < before - 1e-3) {
    resize(true);
    undoLast = () => { prScale /= G.pixelRatioStep; resize(true); };
    return `pixel ratio ${renderer.getPixelRatio().toFixed(2)}`;
  }
  prScale /= G.pixelRatioStep;                    // already at the floor: undo
  if (renderer.shadowMap.enabled && sun.shadow.mapSize.x > 512) {
    const n = sun.shadow.mapSize.x / 2;
    setShadowMapSize(n);
    undoLast = () => setShadowMapSize(n * 2);
    return `shadow map ${n}`;
  }
  if (renderer.shadowMap.enabled) {
    renderer.shadowMap.enabled = false;
    sun.castShadow = false;                       // the lights change: three recompiles the lit materials once
    undoLast = () => { renderer.shadowMap.enabled = true; sun.castShadow = true; };
    return 'shadows off';
  }
  if (post.config.backBlur && T.blur) {
    post.config.backBlur = false;
    undoLast = () => { post.config.backBlur = true; };
    return 'blur off';
  }
  // glass cards: back to the usual cards (CSS blur instead of the shader rim and blur)
  if (glassCards && glassLevel() === 'full') {
    htmlEl.dataset.glass = 'off';
    undoLast = () => { htmlEl.dataset.glass = 'full'; };
    return 'glass off';
  }
  undoLast = null;
  return null;
}, LAYOUT.fpsGovernor, () => {
  const u = undoLast;
  undoLast = null;
  if (u) u();
});

// ------------------------------------------------------------------ loop
let last = performance.now(), fpsAcc = 0, fpsN = 0, fps = 0, poolClock = 0;
// Phones: at most LAYOUT.touch.maxFps frames a second (90/120 Hz screens draw every 2nd or 3rd refresh instead of
// each one; 60 Hz screens are unchanged). drawClock keeps the average rate right on 90 Hz too.
const frameMs = tier.touch && LAYOUT.touch.maxFps > 0 ? 1000 / LAYOUT.touch.maxFps : 0;
// Under a cap the governor's "too slow" line sits below the cap (30 fps cap: 24), or it would always read "slow".
if (frameMs) governor.minFps = Math.min(LAYOUT.fpsGovernor.minFps, (1000 / frameMs) * 0.8);
// Phones, untouched for a while (reading the cards, or just watching): LAYOUT.touch.idleFps (30). Any touch, scroll or
// key brings the full rate back at once. The governor does not judge those slow frames (it would read them as weak).
// Computers (LAYOUT.desktop): the same when the mouse and keys rest; moving the mouse wakes it too.
const IDLE = tier.touch ? LAYOUT.touch : (LAYOUT.desktop || {});
const idleMs = IDLE.idleFps > 0 ? 1000 / IDLE.idleFps : 0;
const idleAfterMs = (IDLE.idleAfterSeconds ?? 10) * 1000;
let drawClock = 0, lastInputAt = performance.now(), wasIdle = false;
// Computers with a 120-144 Hz screen (LAYOUT.desktop.highRefreshHalf): every 2nd refresh (60-72 fps) unless the page
// was scrolled or the mouse moved in the last 0.5 s (then the glass rims keep up with the cards). The refresh is
// measured from the first 30 frames; 60 Hz screens are never capped.
const halfOn = !tier.touch && !!LAYOUT.desktop?.highRefreshHalf;
let halfMs = 0, lastRaf = 0, lastMoveAt = -1e9;
const rafDeltas = [];
const woke = () => { lastInputAt = performance.now(); };
const moved = () => { lastInputAt = lastMoveAt = performance.now(); };
if (idleMs || halfOn) {
  for (const ev of ['pointerdown', 'touchstart', 'touchmove', 'keydown']) window.addEventListener(ev, woke, { passive: true });
  for (const ev of ['scroll', 'wheel']) window.addEventListener(ev, moved, { passive: true });
  if (!tier.touch) window.addEventListener('pointermove', moved, { passive: true });
}
function frame(now) {
  // The next frame is booked first, so one error in a frame is logged and the scene keeps moving.
  requestAnimationFrame(frame);
  giveTurn();                   // loading work waiting for a frame runs right after this one (breathe)
  if (halfOn && rafDeltas.length < 30) {
    if (lastRaf && !document.hidden) rafDeltas.push(now - lastRaf);
    if (rafDeltas.length === 30) {
      const med = rafDeltas.slice().sort((a, b) => a - b)[15];
      if (med > 3 && med < 10) halfMs = 2 * med;          // above 100 Hz: half
    }
  }
  lastRaf = now;
  const idle = idleMs > 0 && now - lastInputAt > idleAfterMs;
  const half = halfMs > 0 && now - lastMoveAt > 500;
  const capMs = idle ? Math.max(idleMs, halfMs) : half ? halfMs : frameMs;
  if (capMs) {
    const since = now - drawClock;
    if (since < capMs - 2) return;
    // Step the clock by whole frames (never ahead of now), so the average rate stays at the cap on any screen.
    drawClock = since < capMs * 2 ? Math.min(now, drawClock + capMs) : now;
  }
  if (idle !== wasIdle) { wasIdle = idle; governor.reset(1); }
  const realDt = Math.max(0, (now - last) / 1000);
  const dt = Math.min(C.maxFrame, realDt);
  last = now;
  world.clock += dt;
  const itemDt = dt * C.timeScale;
  renderer.info.reset();

  // The composition eases toward the one for this screen (first, so everything below projects with this frame's
  // camera). The fog and the focus move back with the camera, so the scene keeps the poster's look.
  composer.tick(dt);
  post.config.cameraPullBack = composer.pullBack;
  if (!idle) governor.tick(realDt);

  // Who stands where this frame; claims and the early pops of victims.
  purgeClaims();
  space.rebuild();
  world.claims.forEach(earlyPop);

  // Fallen things and fallers (sub-steps of at most 1/120 item s).
  const steps = Math.max(1, Math.ceil(itemDt / (1 / 120)));
  const h = itemDt / steps;
  for (let i = 0; i < world.items.length; i++) {
    const it = world.items[i];
    if (it.removing) continue;
    for (let s = 0; s < steps && !it.removing; s++) it.step(h);
    it.tickIdle(dt);
  }
  // The poster's floor objects stroll, tumble, tremble and drift back when bumped.
  tickOriginals(world, dt);
  // Touching pairs bounce ("pon"), then nothing may overlap.
  space.rebuild();
  space.tickContacts(world.clock);
  space.separate(dt);
  for (const it of world.items) if (!it.removing) it.updatePose(itemDt);
  poseOriginals(world, dt);

  // Shape-shifters (video time; their wobble uses item time inside). Their spot's no-overlap disc follows the
  // model they show.
  for (const spot of world.shapeShiftSpots) {
    const sh = spot.shifter;
    if (!sh) continue;
    sh.update(dt);
    spot.sepR = Math.max(spot.r, sh.circle.r);
  }

  // Pops finishing.
  for (let i = world.items.length - 1; i >= 0; i--) {
    const it = world.items[i];
    if (it.removing && it.stepRemove(itemDt)) {
      it.dispose();
      world.items.splice(i, 1);
      world.spots.delete(it);
      world.claims.delete(it);
      removeFrom(world.landedQueue, it);
      it.model.lastUsed = world.clock + 1;
    }
  }
  enforceGroundLimit(Infinity);

  // Crumbs (item time), and what a tap made pop (web).
  tickCrumbs(itemDt);
  tickTapPops(itemDt);
  tickShifterDrops(itemDt);

  // The globe turns (video time), faster while scrolling.
  tickGlobe(dt, realDt);
  // Grass sways in the wind (video time).
  if (world.grass) world.grass.update(world.clock);

  // Taps waiting for a model, and the ready pool.
  if (pending.length) {
    const p = pending[0];
    if (performance.now() - p.t > C.pendingSeconds * 1000) pending.shift();
    else if (spawn(p.kind, p.point, p.size) !== 'later') pending.shift();
  }
  poolClock += dt;
  if (poolClock > 0.5) { poolClock = 0; ensurePool(); }

  for (const fn of world.tickers) fn(dt, itemDt, world);
  if (shadowEvery > 1) {
    // A map that was freed (governor: smaller map) or never drawn must be drawn now, or the shadows break.
    renderer.shadowMap.needsUpdate = !sun.shadow.map || (shadowTick++ % shadowEvery === 0);
  }
  world.render(dt);
  if (imagesRefree && !imagesBack) {     // a lost WebGL context is back and this frame has sent the images again
    imagesRefree = false;
    freeSceneImages();
    for (const m of models) {
      if (!m.images || keepImages) continue;
      for (const t of m.images) renderer.initTexture(t);   // as loadModel does
      freeImages(m.images);
    }
  }

  if (DEBUG) {
    fpsAcc += dt; fpsN++;
    if (fpsAcc > 0.5) {
      fps = fpsN / fpsAcc; fpsAcc = 0; fpsN = 0;
      const floorN = world.items.filter((i) => i.onFloor).length;
      const ready = models.filter((m) => m.template).length;
      debugBox.textContent = `fps ${fps.toFixed(0)}\n`
        + `floor ${world.originalQueue.length + world.landedQueue.length} / target ${world.floorTarget} (UE ${world.floorTargetUE})\n`
        + `originals ${world.originals.filter((o) => o.active).length}  items ${world.items.length} (down ${floorN})\n`
        + `claims ${world.claims.size}  pending ${pending.length}\n`
        + `models loaded ${ready}/${models.length}  loading ${loadingCount}\n`
        + `calls ${renderer.info.render.calls} tris ${(renderer.info.render.triangles / 1000).toFixed(0)}k\n`
        + `tier ${tier.name}${tier.forced ? ' (forced)' : ''}${tier.touch ? ' touch' : ''}${tier.phone ? ' phone' : ''}`
        + `  pr ${renderer.getPixelRatio().toFixed(2)} (dpr ${(window.devicePixelRatio || 1).toFixed(2)})\n`
        + `shadows ${renderer.shadowMap.enabled ? sun.shadow.mapSize.x + (T.shadows === 'soft' ? ' soft' : ' pcf') : 'off'}`
        + `  blur ${T.blur && post.config.backBlur ? 'on' : 'off'}  falling max ${T.maxFalling}\n`
        + `governor ${governor.steps.length ? governor.steps.join(', ') : '-'}${governor.done ? ' (done)' : ''}\n`
        + `layout ${composer.describe()}\n`
        + `text ${htmlEl.dataset.text || '-'}  screen ${lastW}x${lastH}`;
    }
  }
}

if (DEBUG) debugBox.hidden = false;
resize(true);
// The page's web fonts can arrive after the first layout and change the title block's height: measure again then.
document.fonts?.ready.then(() => resize(true));
load().then(async () => {
  world.resize();
  composer.layoutNow(true);     // the first composition, without easing
  // Behind the cover: compile the shaders (in parallel where the GPU can), send the scene to the GPU in pieces
  // (prepareScene) and draw one frame (the shadow map is made there), so the first visible frames do not stall.
  // render(0) moves nothing (it only draws).
  try {
    updateGlass();              // the glass on or off first: the last pass is compiled for the one in use
    await prepareScene();
    // (Phones draw the shadow map only every few frames, shadowEvery: this frame is one of them, so the map is made
    // here and not in the first frame the visitor sees; that frame draws it again, as before.)
    if (shadowEvery > 1) renderer.shadowMap.needsUpdate = true;
    world.render(0);
  } catch (e) { console.warn('warm-up', e); }
  shadersDone();                // (in any case: the models that have arrived go on with their own images)
  await breathe();
  freeSceneImages();            // the scene's images are on the GPU now: their decoded copies can go
  await breathe();              // (the last pause: from the cover's lifting to the first frame nothing may come between)
  const cover = document.getElementById('loading');
  cover.classList.add('done');
  // Once faded, stop the cover's spinning globe (its animation kept running under opacity 0).
  setTimeout(() => cover.classList.add('gone'), 700);
  startDrop();                  // as the loading cover fades, the poster's floating objects drop at once
  turnFresh = true;             // (models still loading may use the time before the first frame: breathe)
  globePx = 0;                  // scrolling done while loading does not fling the globe
  requestAnimationFrame((t) => { last = t; frame(t); });
}).catch((err) => {
  document.querySelector('#loading p').textContent = '読み込みに失敗しました: ' + err.message;
  console.error(err);
});

// For checking in the browser console.
window.__posterRain = {
  world, camera, renderer, scene, post, CONFIG: C, LAYOUT, tier, composer, sun, governor,
  get models() { return models; },
  spawn: (kind = 'scroll', point = null) => spawn(kind, point),
  tapAt: (clientX, clientY) => tapThing(clientX, clientY),
  enforceGroundLimit, gatherOnScreen,
  get images() { return imageStats; },
};
